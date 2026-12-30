package dev.rcx.modules;

import java.util.function.Function;

public final class Promise<T> {
  private final Reply reply;
  private final Function<T, Object> encode;

  Promise(Reply reply, Function<T, Object> encode) {
    this.reply = reply;
    this.encode = encode;
  }

  public void resolve(T value) {
    Object encoded;
    try {
      encoded = encode.apply(value);
    } catch (RuntimeException error) {
      reject(error.toString());
      return;
    }
    reply.send(0, encoded);
  }

  public void reject(String message) {
    reply.send(1, message);
  }
}
