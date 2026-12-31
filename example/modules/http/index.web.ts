import type { HttpSpec } from './index'

const Http: HttpSpec = {
  async post(url, body) {
    const response = await fetch(new URL(url), { method: 'POST', headers: { 'Content-Type': 'application/json' }, body })
    return { status: response.status, body: await response.text() }
  }
}

export default Http
