import { useState } from 'react'
import { useNavigate } from 'react-router'
import Http from './modules/http'

const base = 'https://httpbin.org'

const send = (path, body = '') => Http.post(base + path, body)

const expect = (value, detail) => {
  if (!value) throw new Error(detail)
}

const status = (code) => async () => {
  const reply = await send(`/status/${code}`)
  expect(reply.status === code, `got ${reply.status}`)
}

const echo = async (value) => {
  const reply = await send('/anything', JSON.stringify({ value }))
  expect(reply.status === 200, `got ${reply.status}`)
  expect(JSON.parse(reply.body).json.value === value, 'body changed')
}

const rejects = (url) => async () => {
  expect(await Http.post(url, '').then(() => false, () => true), 'request succeeded')
}

const checks = {
  'Echo': () => echo('hello'),
  'Unicode': () => echo('héllo 你好 مرحبا 👋'),
  '100 KB body': () => echo('x'.repeat(100000)),
  'Status 404': status(404),
  'Status 500': status(500),
  'Slow reply (5 s)': async () => expect((await send('/delay/5')).status === 200, 'bad status'),
  '10 at once': () => Promise.all(Array.from({ length: 10 }, (_, i) => echo(`request ${i}`))),
  'Unknown host rejects': rejects('https://no-such-host.invalid/'),
  'Bad URL rejects': rejects('not a url')
}

export function Network() {
  const navigate = useNavigate()
  const [results, setResults] = useState({})
  const [running, setRunning] = useState(false)

  const run = async () => {
    if (running) return
    setRunning(true)
    setResults({})
    for (const [name, check] of Object.entries(checks)) {
      const start = Date.now()
      const done = (result) => setResults((all) => ({ ...all, [name]: `${result} (${Date.now() - start} ms)` }))
      await Promise.resolve().then(check).then(() => done('PASS'), (error) => done(`FAIL: ${error.message}`))
    }
    setRunning(false)
  }

  return (
    <view className="screen">
      <button onPress={() => navigate(-1)}>Back</button>
      <button onPress={run} disabled={running}>{running ? 'Running' : 'Run network tests'}</button>
      <scroll className="items">
        <view className="stack">
          {Object.keys(checks).map((name) => (
            <text key={name} className="label">{`${name}: ${results[name] ?? '-'}`}</text>
          ))}
        </view>
      </scroll>
    </view>
  )
}
