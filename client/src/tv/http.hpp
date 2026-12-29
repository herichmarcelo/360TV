// Rede do 360TV: http e https, com redirecionamento e certificados públicos. Uma instância por thread.
#pragma once
#include <atomic>
#include <functional>
#include <string>

namespace tvnet {
enum class Fail { None, Offline, Dns, Tls, Timeout, Cancelled, Sink };
struct Reply {
  long status = 0;
  Fail fail = Fail::None;
  long long length = -1;  // Content-Length; -1 = o servidor não informou
  std::string url;        // endereço final, depois dos redirecionamentos
  std::string detail;     // texto técnico para o log, sem o endereço
  bool noRange = false;   // pedimos do meio do arquivo e o servidor mandou do começo
  bool ok() const { return fail == Fail::None && status >= 200 && status < 300; }
};
struct Request { std::string url, agent, referrer; long timeoutMs = 0; long long offset = 0; long silenceMs = 15000; };  // timeoutMs 0 = fluxo contínuo; só o silêncio derruba
using Sink = std::function<bool(const char*, size_t)>;                       // false interrompe a transferência

bool init();
class Http {
  void* easy = nullptr;
public:
  Http();
  ~Http();
  Http(const Http&) = delete;
  Http& operator=(const Http&) = delete;
  Reply get(const Request& request, const std::atomic_bool& stop, const Sink& sink);
  long long length() const;  // Content-Length da transferência em andamento, para usar dentro do sink
  Reply text(const Request& request, const std::atomic_bool& stop, std::string& body, size_t limit);
};
// AES-128-CBC com preenchimento PKCS#7, como o HLS padrão usa. A chave vem do endereço que a própria lista informa.
bool decryptAes128(std::string& data, const unsigned char key[16], const unsigned char iv[16]);
}  // namespace tvnet
