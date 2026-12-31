import Foundation

final class Http: HttpSpec {
  func post(url: String, body: String, promise: Promise<HttpResponse>) throws {
    guard let target = URL(string: url), target.scheme == "https" else {
      throw ModuleError("An https URL is required")
    }
    var request = URLRequest(url: target, timeoutInterval: 30)
    request.httpMethod = "POST"
    request.setValue("application/json", forHTTPHeaderField: "Content-Type")
    request.httpBody = Data(body.utf8)
    URLSession.shared.dataTask(with: request) { data, response, error in
      guard let http = response as? HTTPURLResponse, let data else {
        promise.reject(error?.localizedDescription ?? "No response")
        return
      }
      promise.resolve(HttpResponse(status: Double(http.statusCode), body: String(decoding: data, as: UTF8.self)))
    }.resume()
  }
}
