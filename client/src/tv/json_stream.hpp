// JSON lido aos pedaços, sem montar a árvore: as listas dos provedores passam de 10 MB.
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace tv {
class JsonStream {
public:
  struct Level { bool object; std::string key; };
  std::vector<Level> path;                        // do mais externo para o mais interno; key = campo atual do objeto
  std::function<void(const std::string&)> value;  // texto, número ou booleano do campo path.back().key; null chega vazio
  std::function<void()> closed;                   // um objeto terminou; path ainda o inclui
  bool started = false, broken = false, done = false;

  bool feed(const char* s, size_t n) {
    for (size_t i = 0; i < n && !broken; ++i) step(s[i]);
    return !broken;
  }

private:
  enum { Free, Text, Escape, Unicode, Word } state = Free;
  std::string token;
  bool wantKey = false;
  unsigned code = 0, high = 0; int digits = 0;
  static constexpr size_t most = 8192;

  void add(char c) { if (token.size() < most) token += c; }
  void utf8(unsigned c) {
    if (c < 0x80) add(char(c));
    else if (c < 0x800) { add(char(0xC0 | c >> 6)); add(char(0x80 | (c & 63))); }
    else if (c < 0x10000) { add(char(0xE0 | c >> 12)); add(char(0x80 | (c >> 6 & 63))); add(char(0x80 | (c & 63))); }
    else { add(char(0xF0 | c >> 18)); add(char(0x80 | (c >> 12 & 63))); add(char(0x80 | (c >> 6 & 63))); add(char(0x80 | (c & 63))); }
  }
  void emit() { if (value && !path.empty()) value(token); token.clear(); }
  void step(char c) {
    switch (state) {
      case Text:
        if (c == '\\') state = Escape;
        else if (c == '"') {
          state = Free;
          if (wantKey && !path.empty() && path.back().object) { path.back().key = token; token.clear(); wantKey = false; } else emit();
        } else add(c);
        return;
      case Escape:
        state = Text;
        if (c == 'u') { state = Unicode; code = 0; digits = 0; }
        else if (c == 'n' || c == 'r' || c == 't') add(' ');
        else if (c != 'b' && c != 'f') add(c);
        return;
      case Unicode: {
        int d = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
        if (d < 0) { broken = true; return; }
        code = code * 16 + unsigned(d);
        if (++digits < 4) return;
        state = Text;
        if (code >= 0xD800 && code < 0xDC00) high = code;
        else if (code >= 0xDC00 && code < 0xE000) { if (high) utf8(0x10000 + ((high - 0xD800) << 10) + (code - 0xDC00)); high = 0; }
        else { high = 0; utf8(code < 32 ? ' ' : code); }
        return;
      }
      case Word:
        if (c != ',' && c != '}' && c != ']' && (unsigned char)c > ' ') { add(c); return; }
        state = Free;
        if (token == "null") token.clear();
        emit();
        break;  // o caractere que encerrou ainda vale
      case Free: break;
    }
    if ((unsigned char)c <= ' ' || c == ':' || (!started && (unsigned char)c >= 0x80)) return;  // o BOM do começo não conta
    if (done) return;
    if (!started && c != '{' && c != '[') { broken = true; return; }
    if (c == '{' || c == '[') {
      started = true;
      if (path.size() > 24) { broken = true; return; }
      path.push_back({c == '{', {}}); wantKey = c == '{';
    } else if (c == '}' || c == ']') {
      if (path.empty() || path.back().object != (c == '}')) { broken = true; return; }
      if (c == '}' && closed) closed();
      path.pop_back(); wantKey = false; done = path.empty();
    } else if (c == ',') wantKey = !path.empty() && path.back().object;
    else if (c == '"') { state = Text; token.clear(); high = 0; }
    else { state = Word; token.assign(1, c); }
  }
};
}  // namespace tv
