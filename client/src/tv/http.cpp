#include "tv/http.hpp"

#include <curl/curl.h>
#include <mbedtls/aes.h>

#include <algorithm>
#include <chrono>
#include <cstring>

#include "update-roots.hpp"

namespace tvnet {
namespace {
uint64_t ticks() { return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
struct Transfer {
  const std::atomic_bool& stop;
  const Sink& sink;
  CURL* easy;
  uint64_t patience;
  uint64_t active = ticks();
  bool refused = false, silent = false, noRange = false;
  bool middle = false;
};
size_t write(char* data, size_t unit, size_t count, void* user) {
  auto& t = *static_cast<Transfer*>(user);
  size_t n = unit * count;
  long status = 0;
  curl_easy_getinfo(t.easy, CURLINFO_RESPONSE_CODE, &status);
  if (t.middle && status == 200) { t.noRange = true; return 0; }
  // O corpo de uma página de erro não é vídeo.
  if (status >= 200 && status < 300 && !t.sink(data, n)) { t.refused = true; return 0; }
  t.active = ticks();  // depois do sink: ele pode esperar espaço na fila
  return n;
}
int progress(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  auto& t = *static_cast<Transfer*>(user);
  if (t.stop) return 1;
  if (ticks() - t.active > t.patience) { t.silent = true; return 1; }
  return 0;
}
}  // namespace

bool init() {
  static const bool ready = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
  return ready;
}
Http::Http() { if (init()) easy = curl_easy_init(); }
Http::~Http() { if (easy) curl_easy_cleanup(static_cast<CURL*>(easy)); }

Reply Http::get(const Request& request, const std::atomic_bool& stop, const Sink& sink) {
  Reply reply;
  reply.url = request.url;
  CURL* c = static_cast<CURL*>(easy);
  if (!c) { reply.fail = Fail::Offline; reply.detail = "curl"; return reply; }
  if (stop) { reply.fail = Fail::Cancelled; return reply; }
  curl_easy_reset(c);  // mantém conexões, DNS e sessões TLS
  Transfer t{stop, sink, c, (uint64_t)request.silenceMs};
  t.middle = request.offset > 0;
  std::string range = std::to_string(request.offset) + "-";
  char detail[CURL_ERROR_SIZE] = {};
  curl_blob roots{const_cast<char*>(updateRoots), sizeof(updateRoots), CURL_BLOB_NOCOPY};
  CURLcode rc = CURLE_OK;
  auto set = [&](auto option, auto value) { if (rc == CURLE_OK) rc = curl_easy_setopt(c, option, value); };
  set(CURLOPT_URL, request.url.c_str());
  // Uma lista nunca pode levar a file:// ou a outro protocolo, nem por redirecionamento.
  set(CURLOPT_PROTOCOLS_STR, "http,https");
  set(CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
  set(CURLOPT_FOLLOWLOCATION, 1L);
  set(CURLOPT_MAXREDIRS, 6L);
  set(CURLOPT_CAINFO_BLOB, &roots);
  set(CURLOPT_SSL_VERIFYPEER, 1L);
  set(CURLOPT_SSL_VERIFYHOST, 2L);
  set(CURLOPT_HTTP_VERSION, long(CURL_HTTP_VERSION_1_1));
  set(CURLOPT_USERAGENT, request.agent.empty() ? "360TV/0.9" : request.agent.c_str());
  if (!request.referrer.empty()) set(CURLOPT_REFERER, request.referrer.c_str());
  if (request.offset > 0) set(CURLOPT_RANGE, range.c_str());
  set(CURLOPT_CONNECTTIMEOUT_MS, 10000L);
  if (request.timeoutMs > 0) set(CURLOPT_TIMEOUT_MS, request.timeoutMs);
  set(CURLOPT_NOSIGNAL, 1L);
  set(CURLOPT_TCP_KEEPALIVE, 1L);
  set(CURLOPT_BUFFERSIZE, 64L * 1024);
  set(CURLOPT_ERRORBUFFER, detail);
  set(CURLOPT_WRITEFUNCTION, write);
  set(CURLOPT_WRITEDATA, &t);
  set(CURLOPT_NOPROGRESS, 0L);
  set(CURLOPT_XFERINFOFUNCTION, progress);
  set(CURLOPT_XFERINFODATA, &t);
  if (rc == CURLE_OK) rc = curl_easy_perform(c);
  curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &reply.status);
  char* last = nullptr;
  if (curl_easy_getinfo(c, CURLINFO_EFFECTIVE_URL, &last) == CURLE_OK && last) reply.url = last;
  curl_off_t length = -1;
  if (curl_easy_getinfo(c, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &length) == CURLE_OK) reply.length = length;
  curl_easy_setopt(c, CURLOPT_ERRORBUFFER, nullptr);
  reply.noRange = t.noRange;
  if (rc == CURLE_OK) return reply;
  reply.detail = std::string("curl ") + std::to_string(int(rc)) + " " + curl_easy_strerror(rc);
  if (stop) reply.fail = Fail::Cancelled;
  else if (t.refused) reply.fail = Fail::Sink;
  else if (t.silent || rc == CURLE_OPERATION_TIMEDOUT) reply.fail = Fail::Timeout;
  else if (rc == CURLE_COULDNT_RESOLVE_HOST) reply.fail = Fail::Dns;
  else if (rc == CURLE_PEER_FAILED_VERIFICATION || rc == CURLE_SSL_CONNECT_ERROR) reply.fail = Fail::Tls;
  else reply.fail = Fail::Offline;
  return reply;
}

long long Http::length() const {
  curl_off_t n = -1;
  return easy && curl_easy_getinfo(static_cast<CURL*>(easy), CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &n) == CURLE_OK ? (long long)n : -1;
}
Reply Http::text(const Request& request, const std::atomic_bool& stop, std::string& body, size_t limit) {
  body.clear();
  return get(request, stop, [&](const char* data, size_t n) {
    if (n > limit - body.size()) return false;
    body.append(data, n);
    return true;
  });
}

bool decryptAes128(std::string& data, const unsigned char key[16], const unsigned char iv[16]) {
  if (data.empty() || data.size() % 16) return false;
  unsigned char vector[16];
  std::memcpy(vector, iv, 16);
  auto* bytes = reinterpret_cast<unsigned char*>(data.data());
  mbedtls_aes_context aes;
  mbedtls_aes_init(&aes);
  int r = mbedtls_aes_setkey_dec(&aes, key, 128);
  if (!r) r = mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_DECRYPT, data.size(), vector, bytes, bytes);
  mbedtls_aes_free(&aes);
  unsigned pad = bytes[data.size() - 1];
  if (r || pad < 1 || pad > 16) return false;
  data.resize(data.size() - pad);
  return true;
}
}  // namespace tvnet
