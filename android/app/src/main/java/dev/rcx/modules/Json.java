package dev.rcx.modules;

import java.util.ArrayList;
import java.util.List;
import java.util.function.Function;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

final class Json {
  interface Decode<T> {
    T apply(Object value) throws JSONException;
  }

  static double number(Object value) {
    return ((Number) value).doubleValue();
  }

  static <T> T optional(Object value, Decode<T> decode) throws JSONException {
    return value == null || value == JSONObject.NULL ? null : decode.apply(value);
  }

  static <T> Object nullable(T value, Function<T, Object> encode) {
    return value == null ? JSONObject.NULL : encode.apply(value);
  }

  static <T> List<T> list(JSONArray array, Decode<T> decode) throws JSONException {
    List<T> out = new ArrayList<>();
    for (int i = 0; i < array.length(); i++) out.add(decode.apply(array.get(i)));
    return out;
  }

  static <T> JSONArray array(List<T> list, Function<T, Object> encode) {
    JSONArray out = new JSONArray();
    for (T item : list) out.put(encode.apply(item));
    return out;
  }

  static void put(JSONObject json, String key, Object value) {
    try {
      json.put(key, value == null ? JSONObject.NULL : value);
    } catch (JSONException error) {
      throw new IllegalArgumentException(error);
    }
  }
}
