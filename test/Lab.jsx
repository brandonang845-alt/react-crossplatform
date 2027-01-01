import { useRef, useState } from 'react'
import { useNavigate } from 'react-router'

const posts = Array.from({ length: 5000 }, (_, i) => i + 1)

function Post({ id }) {
  const [liked, setLiked] = useState(false)
  return (
    <view className="row">
      <text className="label">{`Post ${id}`}</text>
      <button onPress={() => setLiked(!liked)}>{liked ? 'Liked' : 'Like'}</button>
    </view>
  )
}

function Screen({ children }) {
  const navigate = useNavigate()
  return (
    <view className="screen">
      <button onPress={() => navigate(-1)}>Back</button>
      {children}
    </view>
  )
}

export function Social() {
  const [feed, setFeed] = useState(posts)
  return (
    <Screen>
      <text className="label">Like Post 1, scroll far down, then add a post. Likes must stay on their own post.</text>
      <button onPress={() => setFeed([feed.length + 1, ...feed])}>Add post at top</button>
      <text href="tel:5550100">Link from a user post: check what it opens</text>
      <text className="label">{'👩‍👩‍👧 مرحبا ' + 'longword'.repeat(30)}</text>
      <list className="items" data={feed} itemHeight={48} renderItem={(id) => <Post id={id} />} />
    </Screen>
  )
}

export function Pos() {
  const [cents, setCents] = useState(0)
  const [charges, setCharges] = useState(0)
  const [pin, setPin] = useState('')
  const busy = useRef(false)
  const charge = () => {
    if (busy.current || !cents) return
    busy.current = true
    setTimeout(() => {
      setCharges((n) => n + 1)
      setCents(0)
      busy.current = false
    }, 1500)
  }
  return (
    <Screen>
      <text className="label">{`Total $${(cents / 100).toFixed(2)}`}</text>
      <button onPress={() => setCents((c) => c + 10)}>Add $0.10</button>
      <button onPress={charge}>Charge (tap twice fast)</button>
      <text className="label">{`Charges made: ${charges}`}</text>
      <text className="label">PIN should be hidden, with a number keyboard</text>
      <textbox className="input" type="password" inputMode="numeric" value={pin} onChange={setPin} placeholder="PIN" />
    </Screen>
  )
}

export function Search() {
  const [query, setQuery] = useState('')
  const [result, setResult] = useState('')
  const latest = useRef(0)
  const search = (text) => {
    setQuery(text)
    const request = ++latest.current
    setTimeout(() => {
      if (request === latest.current) setResult(text ? `Results for ${text}` : '')
    }, Math.max(100, 900 - text.length * 200))
  }
  return (
    <Screen>
      <text className="label">Type quickly. Results must match the box.</text>
      <textbox className="input" value={query} onChange={search} placeholder="Search" />
      <text className="label">{result}</text>
    </Screen>
  )
}
