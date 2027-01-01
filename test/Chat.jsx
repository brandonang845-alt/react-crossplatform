import { useState } from 'react'
import { useNavigate } from 'react-router'
import Http from './modules/http'

const url = 'https://postman-echo.com/post'

export function Chat() {
  const navigate = useNavigate()
  const [messages, setMessages] = useState([])
  const [draft, setDraft] = useState('')
  const [busy, setBusy] = useState(false)

  const append = (text, mine) => setMessages((all) => [...all, { id: all.length, text, mine }])

  const send = async () => {
    const message = draft.trim()
    if (!message || busy) return
    setDraft('')
    setBusy(true)
    append(message, true)
    try {
      const reply = await Http.post(url, JSON.stringify({ message }))
      if (reply.status !== 200) throw new Error(`HTTP ${reply.status}`)
      append(`Echo: ${JSON.parse(reply.body).json.message}`, false)
    } catch (error) {
      append(`Failed: ${error.message}`, false)
    }
    setBusy(false)
  }

  return (
    <view className="screen">
      <button onPress={() => navigate(-1)}>Back</button>
      <scroll className="items">
        <view className="stack">
          {messages.map((m) => (
            <text key={m.id} className={m.mine ? 'bubble mine' : 'bubble'}>{m.text}</text>
          ))}
        </view>
      </scroll>
      <text className="label">{busy ? 'Waiting for reply' : 'Ready'}</text>
      <view className="row">
        <textbox className="input" value={draft} onChange={setDraft} placeholder="Message" />
        <button onPress={send}>Send</button>
      </view>
    </view>
  )
}
