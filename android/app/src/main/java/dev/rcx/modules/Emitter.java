package dev.rcx.modules;

import java.util.function.Function;

public final class Emitter<T> {
  private final Reply reply;
  private final Function<T, Object> encode;

  Emitter(Reply reply, Function<T, Object> encode) {
    this.reply = reply;
    this.encode = encode;
  }

  public void emit(T value) {
    reply.send(2, encode.apply(value));
  }
}
