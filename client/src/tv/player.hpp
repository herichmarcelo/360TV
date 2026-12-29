// Reprodução de um canal. Rede e decodificação têm uma thread cada; a tela chama update() todo quadro.
// Rede -> anel de MPEG-TS -> decodificação -> fila de quadros + som do SDL.
#pragma once
#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "h264.hpp"
#include "tv/hls.hpp"
#include "tv/http.hpp"
#include "yt/thread.hpp"

namespace tv {
enum class State { Connecting, Buffering, Playing, Ended, Failed };
enum class Problem { None, Offline, Dns, Tls, Timeout, Blocked, Gone, Server, Format, Codec, Drm, SplitAudio, Fmp4, Stream };

inline const char* problemText(Problem p) {
  switch (p) {
    case Problem::Offline: return "Não consegui conectar a este canal";
    case Problem::Dns: return "O endereço deste canal não existe mais";
    case Problem::Tls: return "O certificado de segurança do canal não é válido";
    case Problem::Timeout: return "O canal parou de responder";
    case Problem::Blocked: return "O canal recusou o acesso (bloqueio ou assinatura)";
    case Problem::Gone: return "Este canal saiu do ar";
    case Problem::Server: return "O servidor do canal está com erro";
    case Problem::Format: return "Este endereço não é um vídeo compatível";
    case Problem::Codec: return "O vídeo deste canal não é H.264";
    case Problem::Drm: return "Este canal é protegido e não abre aqui";
    case Problem::SplitAudio: return "Canal com áudio separado, ainda sem suporte";
    case Problem::Fmp4: return "Formato de vídeo ainda sem suporte (fMP4)";
    case Problem::Stream: return "O sinal deste canal está com defeito";
    default: return "";
  }
}

struct Frame { double pts = 0; int w = 0, h = 0; float aspect = 1; bool bt709 = false, fullRange = false; std::vector<uint8_t> yuv; };

// Emenda saltos de PTS (troca de programa, propaganda, volta do contador) numa linha do tempo contínua. Som e imagem
// saltam em momentos um pouco diferentes: o deslocamento anterior continua valendo até os dois passarem.
struct Timeline {
  double shift = 0, before = 0;
  bool started = false;
  struct Track { double last = 0; bool any = false; } video, audio;
  double map(Track& t, double raw, double duration) {
    if (!t.any && !started) { shift = before = -raw; started = true; }
    double expected = t.any ? t.last + duration : video.any ? video.last : audio.any ? audio.last : 0;
    double limit = t.any ? 2 : 5;
    double out = raw + shift;
    if (std::fabs(out - expected) > limit) {
      out = raw + before;
      if (std::fabs(out - expected) > limit) { before = shift; shift = expected - raw; out = expected; }
    }
    t.last = out; t.any = true;
    return out;
  }
};

class Session {
public:
  static constexpr int rate = 44100, maxFrames = 12;
  // Só a thread da tela lê ou muda estes.
  State state = State::Connecting;
  bool paused = false;
  std::atomic<int> width{0}, height{0};
  std::atomic<bool> hasAudio{false}, soundUnsupported{false}, live{true};
  std::atomic<unsigned> decoded{0}, segments{0}, jumps{0};
  std::atomic<uint64_t> bytes{0};
  unsigned shown = 0, dropped = 0, stalls = 0;

  Session(tvnet::Request source, SDL_AudioStream* output, int decoderThreads) : request(std::move(source)), audio(output), threads(decoderThreads) {
    ring.resize(4 * 1024 * 1024);
    if (audio) { SDL_PauseAudioStreamDevice(audio); SDL_ClearAudioStream(audio); }
    net = yt::worker([](void* p) { ((Session*)p)->network(); return 0; }, "hls", this);
    dec = yt::worker([](void* p) { ((Session*)p)->decode(); return 0; }, "youtube", this);  // o nome escolhe o núcleo no 360
    if (!net || !dec) fail(Problem::Stream, "thread");
  }
  ~Session() {
    cancel();
    if (net) SDL_WaitThread(net, nullptr);
    if (dec) SDL_WaitThread(dec, nullptr);
    SDL_DestroyCondition(cv); SDL_DestroyMutex(mu);
  }
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;

  // Não espera nada: o dono guarda a sessão até finished() para a tela não travar ao trocar de canal.
  void cancel() {
    SDL_LockMutex(mu); stop = true; SDL_BroadcastCondition(cv); SDL_UnlockMutex(mu);
  }
  bool finished() const { return (!net || netDone) && (!dec || decDone); }
  Problem problem() const { return trouble; }
  std::string detail() { SDL_LockMutex(mu); auto s = why; SDL_UnlockMutex(mu); return s; }

  void pause(bool on) {
    if (paused == on || state != State::Playing) return;
    paused = on;
    if (audio) { if (on) SDL_PauseAudioStreamDevice(audio); else SDL_ResumeAudioStreamDevice(audio); }
  }
  double position() const { return clock; }

  // Devolve o quadro que passa a valer agora, ou nada. Quem recebe devolve com recycle().
  std::unique_ptr<Frame> update(uint64_t nowNs) {
    double dt = lastNs ? std::min((nowNs - lastNs) / 1e9, .25) : 0;
    lastNs = nowNs;
    if (state == State::Failed || state == State::Ended || stop) return {};
    double queued = audio ? SDL_GetAudioStreamQueued(audio) / double(rate * 8) : 0;
    std::unique_ptr<Frame> out;
    SDL_LockMutex(mu);
    if (state != State::Playing) {
      if (state == State::Connecting && opened) state = State::Buffering;
      bool ready = (int)frames.size() >= maxFrames, sound = !audio || !expectAudio || queued > .4;
      if (!ready) fullSince = 0; else if (!fullSince) fullSince = nowNs;
      // Imagem pronta e nada de som em 3 s: começa assim mesmo.
      if (!frames.empty() && (decEnded || (ready && (sound || nowNs - fullSince > 3000000000ull)))) {
        fullSince = 0;
        state = State::Playing; paused = false; clock = frames.front()->pts;
        if (audio) SDL_ResumeAudioStreamDevice(audio);
      }
    } else if (!paused) {
      clock += dt;
      if (queued > 0) {  // o som manda; diferenças pequenas são absorvidas aos poucos
        double diff = audioEnd - queued - .04 - clock;
        clock += std::fabs(diff) > .12 ? diff : diff * .08;
      } else if (!frames.empty() && frames.front()->pts - clock > 1) clock = frames.front()->pts;
    }
    if (state == State::Playing && !paused) {
      while (!frames.empty() && frames.front()->pts <= clock) {
        if (out) { ++dropped; spare.push_back(std::move(out)); }
        out = std::move(frames.front()); frames.pop_front();
      }
      if (out) ++shown;
      if (!out && frames.empty() && queued < .02) {
        if (decEnded) state = trouble == Problem::None ? State::Ended : State::Failed;
        else { state = State::Buffering; ++stalls; }
        if (audio) SDL_PauseAudioStreamDevice(audio);
      }
    } else if (decEnded && frames.empty()) state = trouble == Problem::None ? State::Ended : State::Failed;
#ifndef __XSDK__
    static const bool trace = std::getenv("TV_SYNC") != nullptr;  // diagnóstico da sincronia, só no PC
    if (static uint64_t last = 0; trace && nowNs - last > 500000000) {
      last = nowNs;
      std::fprintf(stderr, "sync: t %.2f estado %d clock %.3f som-fim %.3f som-fila %.3f quadros %u mostrados %u saltos %u\n", nowNs / 1e9, (int)state, clock, audioEnd, queued, (unsigned)frames.size(), shown, jumps.load());
    }
#endif
    SDL_BroadcastCondition(cv);
    SDL_UnlockMutex(mu);
    return out;
  }
  void recycle(std::unique_ptr<Frame> f) { SDL_LockMutex(mu); if (spare.size() < 4) spare.push_back(std::move(f)); SDL_UnlockMutex(mu); }

private:
  tvnet::Request request;
  SDL_AudioStream* audio;
  int threads;
  SDL_Mutex* mu = SDL_CreateMutex();
  SDL_Condition* cv = SDL_CreateCondition();
  SDL_Thread *net = nullptr, *dec = nullptr;
  std::atomic_bool stop{false}, netDone{false}, decDone{false};
  std::atomic<Problem> trouble{Problem::None};
  std::string why;
  std::vector<uint8_t> ring; size_t head = 0, count = 0; bool netEnded = false;
  std::deque<std::unique_ptr<Frame>> frames; std::vector<std::unique_ptr<Frame>> spare;
  bool decEnded = false, opened = false;
  double clock = 0, audioEnd = 0;
  uint64_t lastNs = 0, fullSince = 0;
  std::atomic<bool> expectAudio{false};

  void fail(Problem p, const std::string& reason) {
    SDL_LockMutex(mu);
    if (trouble == Problem::None && !stop) { trouble = p; why = reason; }
    SDL_UnlockMutex(mu);
  }
  bool failReply(const tvnet::Reply& r) {
    using F = tvnet::Fail;
    if (r.fail == F::Cancelled) return false;
    Problem p = r.fail == F::Dns ? Problem::Dns : r.fail == F::Tls ? Problem::Tls : r.fail == F::Timeout ? Problem::Timeout : r.fail == F::Sink ? Problem::Format
              : r.fail == F::Offline ? Problem::Offline : r.status == 401 || r.status == 403 || r.status == 451 || r.status == 429 ? Problem::Blocked
              : r.status == 404 || r.status == 410 ? Problem::Gone : Problem::Server;
    fail(p, "HTTP " + std::to_string(r.status) + " " + r.detail);
    return false;
  }
  bool nap(int ms) { for (; ms > 0 && !stop; ms -= 50) SDL_Delay(50); return !stop; }

  // ------------------------------------------------------------ rede
  bool put(const char* data, size_t n) {
    bytes += n;
    while (n) {
      SDL_LockMutex(mu);
      while (count == ring.size() && !stop && !decDone) SDL_WaitConditionTimeout(cv, mu, 100);
      if (stop || decDone) { SDL_UnlockMutex(mu); return false; }
      size_t tail = (head + count) % ring.size(), k = std::min({n, ring.size() - count, ring.size() - tail});
      std::memcpy(ring.data() + tail, data, k); count += k;
      SDL_BroadcastCondition(cv); SDL_UnlockMutex(mu);
      data += k; n -= k;
    }
    return true;
  }
  static bool isTs(const std::string& s) { return s.size() > 188 && s[0] == 0x47 && s[188] == 0x47; }
  tvnet::Request to(const std::string& url, long timeout) const { return {url, request.agent, request.referrer, timeout}; }

  void network() {
    tvnet::Http http;
    enum { UNKNOWN, LIST, TS } kind = UNKNOWN;
    std::string body;
    int retries = 0;
    while (!stop) {
      uint64_t got = 0;
      auto reply = http.get(to(request.url, 0), stop, [&](const char* data, size_t n) {
        got += n;
        if (kind == TS) return put(data, n);
        if (body.size() + n > 4 * 1024 * 1024) return false;
        body.append(data, n);
        if (kind == UNKNOWN && body.size() > 188) {
          if (isTs(body)) { kind = TS; std::string first; first.swap(body); return put(first.data(), first.size()); }
          if (body.find("#EXTM3U") < 16) kind = LIST; else return false;
        }
        return true;
      });
      if (kind == UNKNOWN && body.find("#EXTM3U") < 16) kind = LIST;  // playlist menor que um pacote TS
      if (stop || decDone) break;
      if (kind == LIST) { if (reply.ok()) playlist(http, std::move(body), reply.url); else failReply(reply); break; }
      if (kind == UNKNOWN) { if (reply.ok()) fail(Problem::Format, "conteúdo desconhecido"); else failReply(reply); break; }
      if (reply.ok() && reply.length > 0) { live = false; break; }  // arquivo inteiro
      // Transmissão contínua que caiu: tenta voltar, sem insistir para sempre.
      if (got > 1024 * 1024) retries = 0;
      if (++retries > 4) { if (reply.ok()) fail(Problem::Timeout, "a transmissão continua caindo"); else failReply(reply); break; }
      if (!nap(500 * retries)) break;
    }
    SDL_LockMutex(mu); netEnded = true; SDL_BroadcastCondition(cv); SDL_UnlockMutex(mu);
    netDone = true;
  }
  void playlist(tvnet::Http& http, std::string text, std::string url) {
    if (hls::isMaster(text)) {
      hls::Variant v;
      auto choice = hls::choose(hls::parseMaster(text, url), v);
      if (choice != hls::Choice::Ok) { fail(choice == hls::Choice::SplitAudio ? Problem::SplitAudio : Problem::Codec, "nenhuma variante compatível"); return; }
      auto r = http.text(to(v.url, 15000), stop, text, 4 * 1024 * 1024);
      if (!r.ok()) { failReply(r); return; }
      url = r.url;
      request.url = v.url;
    }
    std::string keyUrl, key, data;
    long long next = -1;
    int failures = 0, reloads = 0;
    uint64_t fresh = SDL_GetTicks();
    while (!stop) {
      auto list = hls::parseMedia(text, url);
      using T = hls::Trouble;
      if (list.trouble != T::None && !(list.trouble == T::Empty && next >= 0)) {
        fail(list.trouble == T::Drm ? Problem::Drm : list.trouble == T::Fmp4 ? Problem::Fmp4 : Problem::Format, "playlist sem suporte"); return;
      }
      live = !list.ended;
      if (list.trouble == T::None) {
        long long edge = std::max(list.first, list.last() - 2);
        if (next < 0) next = list.ended ? list.first : edge;
        else if (next < list.first) next = list.first;             // ficamos para trás
        else if (next > list.last() + 1 + (long long)list.segments.size()) next = edge;  // o servidor recomeçou a contagem
      }
      bool reload = false;
      while (!stop && !reload && list.trouble == T::None && next <= list.last()) {
        const auto& s = list.segments[size_t(next - list.first)];
        auto r = http.text(to(s.url, 30000), stop, data, 16 * 1024 * 1024);
        if (stop) return;
        if (!r.ok()) {
          if (++failures > 6) { failReply(r); return; }
          if (r.status == 404 || r.status == 410 || failures % 3 == 0) ++next;  // segmento perdido: segue para o próximo
          reload = !list.ended;
          if (!nap(400)) return;
          continue;
        }
        if (!s.keyUrl.empty()) {
          if (s.keyUrl != keyUrl) {
            r = http.text(to(s.keyUrl, 15000), stop, key, 64);
            if (!r.ok()) { failReply(r); return; }
            keyUrl = s.keyUrl;
          }
          unsigned char iv[16];
          if (key.size() != 16 || !hls::vectorFor(s, next, iv) || !tvnet::decryptAes128(data, (const unsigned char*)key.data(), iv)) {
            fail(Problem::Drm, "segmento cifrado não abriu"); return;
          }
        }
        if (!isTs(data)) {
          if (data.size() > 8 && (!data.compare(4, 4, "styp") || !data.compare(4, 4, "moof"))) { fail(Problem::Fmp4, "segmento fMP4"); return; }
          if (++failures > 6 || !segments) { fail(Problem::Format, "segmento não é MPEG-TS"); return; }
          ++next; continue;
        }
        if (!put(data.data(), data.size())) return;
        failures = 0; ++segments; ++next; fresh = SDL_GetTicks();
      }
      if (stop || (list.ended && next > list.last())) return;
      if (SDL_GetTicks() - fresh > 40000) { fail(Problem::Timeout, "playlist sem segmento novo"); return; }
      if (!reload && !nap(int(std::clamp(list.target * 400, 500., 4000.)))) return;
      std::string update;
      auto r = http.text(to(request.url, 15000), stop, update, 4 * 1024 * 1024);
      if (r.ok() && update.find("#EXTM3U") < 16 && !hls::isMaster(update)) { text = std::move(update); url = r.url; reloads = 0; }
      else if (stop) return;
      else if (++reloads > 5) { if (r.ok()) fail(Problem::Format, "playlist inválida"); else failReply(r); return; }
    }
  }

  // ------------------------------------------------------------ decodificação
  static int read(void* user, uint8_t* out, int size) {
    auto& s = *(Session*)user;
    SDL_LockMutex(s.mu);
    while (!s.count && !s.stop && !s.netEnded) SDL_WaitConditionTimeout(s.cv, s.mu, 200);
    size_t n = std::min({s.count, (size_t)size, s.ring.size() - s.head});
    if (n && !s.stop) {
      std::memcpy(out, s.ring.data() + s.head, n);
      s.head = (s.head + n) % s.ring.size(); s.count -= n;
      SDL_BroadcastCondition(s.cv);
    }
    SDL_UnlockMutex(s.mu);
    return s.stop ? AVERROR_EXIT : n ? (int)n : AVERROR_EOF;
  }
  bool queueVideo(const AVFrame* f, double pts) {
    std::unique_ptr<Frame> out;
    SDL_LockMutex(mu);
    while ((int)frames.size() >= maxFrames + 6 && !stop) SDL_WaitConditionTimeout(cv, mu, 200);
    if (!spare.empty()) { out = std::move(spare.back()); spare.pop_back(); }
    SDL_UnlockMutex(mu);
    if (stop) return false;
    if (!out) out = std::make_unique<Frame>();
    int w = f->width, h = f->height, cw = (w + 1) / 2, ch = (h + 1) / 2;
    out->pts = pts; out->w = w; out->h = h;
    out->yuv.resize((size_t)w * h + (size_t)cw * ch * 2);
    uint8_t* to = out->yuv.data();
    for (int p = 0; p < 3; ++p) {
      int pw = p ? cw : w, ph = p ? ch : h;
      for (int y = 0; y < ph; ++y, to += pw) std::memcpy(to, f->data[p] + (ptrdiff_t)y * f->linesize[p], (size_t)pw);
    }
    double sar = f->sample_aspect_ratio.num > 0 && f->sample_aspect_ratio.den > 0 ? av_q2d(f->sample_aspect_ratio) : 1;
    out->aspect = float(sar * w / h);
    if (out->aspect < .5f || out->aspect > 3) out->aspect = float(w) / h;
    out->bt709 = f->colorspace == AVCOL_SPC_BT709 || (f->colorspace == AVCOL_SPC_UNSPECIFIED && h > 576);
    out->fullRange = f->color_range == AVCOL_RANGE_JPEG || f->format == AV_PIX_FMT_YUVJ420P;
    width = w; height = h; ++decoded;
    SDL_LockMutex(mu); frames.push_back(std::move(out)); opened = true; SDL_UnlockMutex(mu);
    return true;
  }
  void queueAudio(const std::vector<float>& pcm, int samples, double pts) {
    SDL_LockMutex(mu);  // com a sessão cancelada o som já é do próximo canal
    if (!stop && samples > 0) { if (audio) SDL_PutAudioStreamData(audio, pcm.data(), samples * 8); audioEnd = pts + samples / double(rate); hasAudio = true; }
    SDL_UnlockMutex(mu);
  }
  void decode() {
    h264::Stream s;
    int r = s.open(this, read, threads, false);
    if (!stop && r < 0) {
      bool other = false;
      if (s.fmt) for (unsigned i = 0; i < s.fmt->nb_streams; ++i) if (s.fmt->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) other = true;
      fail(other ? Problem::Codec : Problem::Stream, "abertura " + std::to_string(r));
    }
    if (!stop && r >= 0) {
      if (s.ai >= 0) { if (s.track(s.ai, AV_CODEC_ID_AAC, s.audio, 1) < 0) s.ai = -1; else expectAudio = true; }
      else for (unsigned i = 0; i < s.fmt->nb_streams; ++i) if (s.fmt->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) soundUnsupported = true;
      s.wrap33 = false;  // a Timeline cuida da volta do contador
      loop(s);
    }
    SDL_LockMutex(mu); decEnded = true; SDL_BroadcastCondition(cv); SDL_UnlockMutex(mu);
    decDone = true;
  }
  void loop(h264::Stream& s) {
    Timeline time;
    bool key = false;
    int errors = 0, skipped = 0;
    double frameTime = 1 / 30.;
    auto drain = [&](bool video) {
      auto* codec = video ? s.video : s.audio;
      while (!stop) {
        int r = avcodec_receive_frame(codec, s.frame);
        if (r < 0) return;
        double raw = s.pts(video ? s.vi : s.ai);
        if (video) {
          if (s.frame->format != AV_PIX_FMT_YUV420P && s.frame->format != AV_PIX_FMT_YUVJ420P) { fail(Problem::Codec, "formato de pixel"); av_frame_unref(s.frame); return; }
          double last = time.video.last, shift = time.shift; bool any = time.video.any;
          double pts = std::isfinite(raw) ? time.map(time.video, raw, frameTime) : (time.video.last += frameTime);
          if (time.shift != shift && any) ++jumps;
          if (any && pts > last && pts - last < .2) frameTime = pts - last;
          queueVideo(s.frame, pts);
        } else {
          int n = s.convert(s.frame);
          if (n == AVERROR_INPUT_CHANGED) { swr_free(&s.swr); av_channel_layout_uninit(&s.layout); n = s.convert(s.frame); }
          if (n > 0) queueAudio(s.pcm, n, std::isfinite(raw) ? time.map(time.audio, raw, n / double(rate)) : (time.audio.last += n / double(rate)));
        }
        errors = 0;
        av_frame_unref(s.frame);
      }
    };
    // Há canais que gravam o som segundos depois da imagem. Com a fila de quadros cheia a leitura continua: o vídeo
    // espera ainda comprimido até o som ter folga, com teto de memória.
    std::deque<AVPacket*> waiting;
    size_t held = 0;
    bool ended = false;
    auto decodePacket = [&](AVPacket* packet, bool video) {
      int r = avcodec_send_packet(video ? s.video : s.audio, packet);
      if (r < 0 && r != AVERROR(EAGAIN) && ++errors > 500) fail(Problem::Stream, "decodificador " + std::to_string(r));
      drain(video);
    };
    while (!stop && trouble != Problem::Codec && errors <= 500) {
      SDL_LockMutex(mu);
      bool room = (int)frames.size() < maxFrames;
      double from = state == State::Playing ? clock : frames.empty() ? audioEnd : frames.front()->pts;
      bool wantSound = expectAudio && audioEnd - from < 1.2;
      if ((!room || waiting.empty()) && (ended || (!room && (!wantSound || held > 4 * 1024 * 1024)))) {
        if (ended && waiting.empty()) { SDL_UnlockMutex(mu); break; }
        SDL_WaitConditionTimeout(cv, mu, 50);
        SDL_UnlockMutex(mu);
        continue;
      }
      SDL_UnlockMutex(mu);
      if (room && !waiting.empty()) {
        AVPacket* packet = waiting.front(); waiting.pop_front(); held -= (size_t)packet->size;
        decodePacket(packet, true);
        av_packet_free(&packet);
        if (ended || !wantSound) continue;  // sem som sobrando, lê mais um pacote na mesma volta
      }
      if (ended || held > 4 * 1024 * 1024) continue;
      int r = av_read_frame(s.fmt, s.pkt);
      if (r == AVERROR(EAGAIN)) continue;
      if (r < 0) { ended = true; continue; }
      bool video = s.pkt->stream_index == s.vi, sound = s.ai >= 0 && s.pkt->stream_index == s.ai;
      if (video && !key) {  // entrar no meio da transmissão: espera um quadro completo
        key = (s.pkt->flags & AV_PKT_FLAG_KEY) != 0;
        if (!key && ++skipped > 600) key = true;
      }
      if (video && key) {
        AVPacket* packet = av_packet_alloc();
        if (!packet) { fail(Problem::Stream, "memória"); break; }
        av_packet_move_ref(packet, s.pkt);
        held += (size_t)packet->size; waiting.push_back(packet);
      } else if (sound && key) decodePacket(s.pkt, false);
      av_packet_unref(s.pkt);
    }
    for (AVPacket* packet : waiting) av_packet_free(&packet);
    if (!stop && s.video) { avcodec_send_packet(s.video, nullptr); drain(true); }
    if (!stop && !decoded) fail(Problem::Stream, "nenhum quadro decodificado");
  }
};
}  // namespace tv
