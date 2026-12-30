package dev.rcx.modules;

interface Reply {
  void send(int status, Object value);
}
