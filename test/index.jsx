import { memo, useCallback, useEffect, useState } from 'react'
import { render } from 'rcx'
import './app.css'
import logo from './logo.png'
import { Badge } from './Badge'
import Device from './modules/device'
import { Chat } from './Chat'
import { Checks } from './Checks'
import { Social, Pos, Search } from './Lab'
import { Network } from './Network'
import { CssTest } from './CssTest'
import { Routes, Route, useNavigate } from 'react-router'

<web-import>
import { MemoryRouter as Router } from 'react-router'
</web-import>
<native-import>
import { MemoryRouter as Router } from 'react-router'
</native-import>

<web-only>
const hint = 'Press Enter or click Add'
</web-only>
<native-only>
const hint = 'Tap Add'
</native-only>

const TaskRow = memo(function TaskRow({ task, onToggle }) {
  const toggle = useCallback(() => onToggle(task.id), [onToggle, task.id])
  return (
    <view className="row">
      <checkbox checked={task.done} onChange={toggle} />
      <text className="label">{task.title}</text>
    </view>
  )
})

function BatteryStatus() {
  const [status, setStatus] = useState('Battery unknown')

  useEffect(
    () => Device.watchBattery(({ level, charging }) => setStatus(`Battery ${Math.round(level * 100)}%${charging ? ', charging' : ''}`)),
    []
  )

  return (
    <view className="row">
      <text className="label">{status}</text>
      <button className="rounded-lg bg-blue-600 px-4 py-2 font-semibold text-white" onPress={() => Device.vibrate(100)}>Vibrate</button>
    </view>
  )
}

function About() {
  const navigate = useNavigate()
  return (
    <view className="screen">
      <text className="title" headingRank={1}>About</text>
      <text className="label">{Device.model()}</text>
      <BatteryStatus />
      <scroll className="items">
        <view className="stack">
          <text className="subtitle" headingRank={2}>Embedded HTML</text>
          <webview className="frame" title="Welcome" html="<p>Hello from a webview</p>" />
          <text href="https://react.dev">Read about React</text>
        </view>
      </scroll>
      <button onPress={() => navigate(-1)}>Back</button>
    </view>
  )
}

export default function App() {
  return (
    <Router>
      <Routes>
        <Route path="/" element={<Home />} />
        <Route path="/about" element={<About />} />
        <Route path="/chat" element={<Chat />} />
        <Route path="/checks" element={<Checks />} />
        <Route path="/social" element={<Social />} />
        <Route path="/pos" element={<Pos />} />
        <Route path="/search" element={<Search />} />
        <Route path="/network" element={<Network />} />
        <Route path="/css" element={<CssTest />} />
      </Routes>
    </Router>
  )
}

function Home() {
  const [tasks, setTasks] = useState(() =>
    Array.from({ length: 500 }, (_, i) => ({ id: i + 1, title: `Task ${i + 1}`, done: false }))
  )
  const [draft, setDraft] = useState('')
  const [dim, setDim] = useState(false)

  const add = () => {
    if (!draft.trim()) return
    setTasks([...tasks, { id: tasks.length + 1, title: draft, done: false }])
    setDraft('')
  }
  const toggle = useCallback((id) => {
    setTasks((current) => current.map((task) => (task.id === id ? { ...task, done: !task.done } : task)))
  }, [])
  const renderTask = useCallback((task) => <TaskRow task={task} onToggle={toggle} />, [toggle])

  return (
    <view className="screen">
      <view className="row">
        <image className="logo" src={logo} />
        <text className="title" headingRank={1}>Tasks ({tasks.length})</text>
        <Badge />
      </view>
      <text>{hint}</text>
      <web-only>
        <text className="label">You only see this on web</text>
      </web-only>
      <native-only>
        <text className="label">You only see this on native</text>
      </native-only>
      <text href="/about">About this app</text>
      <text href="/chat">Chat test</text>
      <text href="/checks">Self checks</text>
      <text href="/social">Social test</text>
      <text href="/pos">POS test</text>
      <text href="/search">Search test</text>
      <text href="/network">Network test</text>
      <native-only>
        <text href="/css">CSS test</text>
      </native-only>
      <view className="row">
        <textbox className="input" value={draft} onChange={setDraft} placeholder="New task" />
        <button onPress={add}>Add</button>
      </view>
      <list
        className={dim ? 'items dim' : 'items'}
        data={tasks}
        itemHeight={40}
        renderItem={renderTask}
      />
      <view className="row">
        <switch checked={dim} onChange={setDim} />
        <text>Dim list</text>
      </view>
    </view>
  )
}

<web-only>
if (typeof document !== 'undefined') render(App)
</web-only>
<native-only>
render(App)
</native-only>
