import { useEffect, useState } from 'react'
import { useNavigate } from 'react-router'
import Device from './modules/device'
import Http from './modules/http'

const expect = (value) => {
  if (!value) throw new Error('unexpected result')
}

const checks = {
  'Sync native call': () => expect(Device.model()),
  'Async native call': async () => expect((await Device.battery()).level !== undefined),
  'Timer': () => new Promise((resolve) => setTimeout(resolve, 100)),
  'URL parsing': () => expect(new URL('https://a.test/?q=1').searchParams.get('q') === '1'),
  'Structured clone': () => expect(structuredClone({ a: [1] }).a[0] === 1),
  'Abort signal': () => {
    const controller = new AbortController()
    controller.abort()
    expect(controller.signal.aborted)
  },
  'Unicode round trip': async () => {
    const message = 'héllo 你好 👋'
    const reply = await Http.post('https://postman-echo.com/post', JSON.stringify({ message }))
    expect(JSON.parse(reply.body).json.message === message)
  },
  'Large message': async () => {
    const message = 'x'.repeat(20000)
    const reply = await Http.post('https://postman-echo.com/post', JSON.stringify({ message }))
    expect(JSON.parse(reply.body).json.message.length === message.length)
  },
  'Bad URL rejects': async () => {
    const failed = await Http.post('not a url', '').then(() => false, () => true)
    expect(failed)
  }
}

export function Checks() {
  const navigate = useNavigate()
  const [results, setResults] = useState({})

  useEffect(() => {
    for (const [name, check] of Object.entries(checks)) {
      const done = (result) => setResults((all) => ({ ...all, [name]: result }))
      Promise.resolve().then(check).then(() => done('PASS'), (error) => done(`FAIL: ${error.message}`))
    }
  }, [])

  return (
    <view className="screen">
      <button onPress={() => navigate(-1)}>Back</button>
      <scroll className="items">
        <view className="stack">
          {Object.keys(checks).map((name) => (
            <text key={name} className="label">{`${name}: ${results[name] ?? 'running'}`}</text>
          ))}
          <text className="label">Bad percentage below must not crash</text>
          <view style={{ width: 'abc%', height: 8, backgroundColor: '#cccccc' }} />
        </view>
      </scroll>
    </view>
  )
}
