import { useState } from 'react'
import { render } from 'rcx'
import './app.css'

function App() {
  const [showMessage, setShowMessage] = useState(false)

  return (
    <view className="screen">
      {showMessage && <text className="message">Hello world!</text>}
      <button onPress={() => setShowMessage(true)}>Click me</button>
    </view>
  )
}

export default App

<web-only>
if (typeof document !== 'undefined') render(App)
</web-only>
<native-only>
render(App)
</native-only>
