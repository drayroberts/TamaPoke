#pragma once
#include "fake.h"
enum HTTPMethod { HTTP_GET = 1, HTTP_POST = 3 };
struct WebServer {
  typedef std::function<void(void)> THandlerFunction;
  std::map<std::string, THandlerFunction> h; THandlerFunction nf; std::map<std::string, std::string> args;
  int code = 0; std::string body; static WebServer *live;
  WebServer(int = 80) { live = this; }
  ~WebServer() { live = nullptr; }
  void on(const char *u, THandlerFunction f) { h[u] = f; }
  void on(const char *u, HTTPMethod, THandlerFunction f) { h[u] = f; }
  void onNotFound(THandlerFunction f) { nf = f; }
  void begin() {} void stop() {} void handleClient() {}
  String arg(const String &n) const { auto i = args.find(n.s); return i == args.end() ? String("") : String(i->second); }
  void sendHeader(const String &, const String &, bool = false) {}
  void send(int c, const char *, const char *b) { code = c; body = b; }
  void hit(const std::string &u) { if (h.count(u)) h[u](); else nf(); }
};
