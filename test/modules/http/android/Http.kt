package dev.rcx.modules

import java.net.URL
import javax.net.ssl.HttpsURLConnection
import kotlin.concurrent.thread

class Http : HttpSpec() {
  override fun post(url: String, body: String, promise: Promise<HttpResponse>) {
    val target = URL(url)
    require(target.protocol == "https") { "An https URL is required" }
    thread {
      try {
        val connection = target.openConnection() as HttpsURLConnection
        connection.requestMethod = "POST"
        connection.connectTimeout = 30000
        connection.readTimeout = 30000
        connection.doOutput = true
        connection.setRequestProperty("Content-Type", "application/json")
        connection.outputStream.use { it.write(body.toByteArray()) }
        val status = connection.responseCode
        val stream = if (status < 400) connection.inputStream else connection.errorStream
        val text = stream?.bufferedReader()?.use { it.readText() } ?: ""
        promise.resolve(HttpResponse(status.toDouble(), text))
      } catch (error: Exception) {
        promise.reject(error.toString())
      }
    }
  }
}
