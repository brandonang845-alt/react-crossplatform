import { useEffect, useState } from 'react'
import { useNavigate } from 'react-router'
import logo from './logo.png'
import { sampleKeyframe } from '../src/styles.js'

const animations = [
  ['k-fade', 'linear'],
  ['k-color', 'linear'],
  ['k-size', 'ease-in-out'],
  ['k-move', 'ease'],
  ['k-move', 'ease-in'],
  ['k-move', 'ease-out'],
  ['k-move', 'steps(4)'],
  ['k-move', 'cubic-bezier(0.7, 0, 0.3, 1)'],
  ['k-shape', 'linear'],
  ['k-spin', 'linear'],
  ['k-skew', 'linear']
]

const gaps = [
  ['g-zindex', 'z-index'],
  ['g-visibility', 'visibility'],
  ['g-margin-auto', 'margin: auto'],
  ['g-order', 'order'],
  ['g-outline', 'outline'],
  ['g-dashed', 'dashed border'],
  ['g-inset-shadow', 'inset shadow'],
  ['g-conic', 'conic-gradient'],
  ['g-repeating', 'repeating gradient'],
  ['g-blend', 'mix-blend-mode'],
  ['g-translate', 'translate'],
  ['g-rotate', 'rotate'],
  ['g-scale', 'scale']
]

const textGaps = [
  ['g-nowrap', 'nowrap and ellipsis'],
  ['g-tshadow', 'text-shadow'],
  ['g-word', 'word-spacing'],
  ['g-indent', 'text-indent'],
  ['g-justify', 'text-align: justify'],
  ['g-rtl', 'direction: rtl']
]

function Section({ title, children }) {
  return (
    <view className="stack">
      <text className="subtitle" headingRank={2}>{title}</text>
      {children}
    </view>
  )
}

function Swatches({ names }) {
  return (
    <view className="t-wrap">
      {names.map((name) => (
        <view key={name} className="stack">
          <view className={`t-box ${name}`} />
          <text className="t-label">{name}</text>
        </view>
      ))}
    </view>
  )
}

function Toggles() {
  const [on, setOn] = useState(false)

  return (
    <Section title="View-based switch and checkbox">
      <view className="t-wrap">
        <switch checked={on} onChange={setOn} />
        <switch className="g-switch" checked={on} onChange={setOn} />
        <switch checked={on} disabled />
        <checkbox checked={on} onChange={setOn} />
        <checkbox className="g-check" checked={on} onChange={setOn} />
        <checkbox checked={on} disabled />
      </view>
    </Section>
  )
}

function Animations() {
  const [running, setRunning] = useState(true)
  const [progress, setProgress] = useState(0)

  useEffect(() => {
    if (!running) return
    const timer = setTimeout(() => setProgress((p) => (p >= 1 ? 0 : Math.min(1, p + 0.02))), 32)
    return () => clearTimeout(timer)
  }, [running, progress])

  return (
    <Section title="Keyframe animations">
      <button onPress={() => setRunning(!running)}>{running ? 'Pause' : 'Play'}</button>
      <text className="t-label">{`Progress ${Math.round(progress * 100)}%`}</text>
      {animations.map(([name, easing]) => (
        <view key={name + easing} className="stack">
          <text className="t-label">{`${name} (${easing})`}</text>
          <view className="t-box" style={sampleKeyframe(name, progress, easing)} />
        </view>
      ))}
    </Section>
  )
}

export function CssTest() {
  const navigate = useNavigate()

  return (
    <view className="screen">
      <button onPress={() => navigate(-1)}>Back</button>
      <scroll className="items">
        <view className="stack">
          <Section title="CSS animation, transition and :active">
            <view className="t-wrap">
              <view className="t-box a-pulse" />
              <view className="t-box a-spin" />
              <view className="t-box a-press" onPress={() => {}} />
            </view>
            <text className="t-label">Hold the third box</text>
            <text className="t-label a-space">letter-spacing</text>
          </Section>
          <Section title="Shadow, gradient, border, 3D">
            <Swatches names={['p-shadow', 'p-linear', 'p-radial', 'p-corners', 'p-sides', 'p-origin', 'p-3d', 'p-ellipse']} />
            <text className="t-label p-line">monospace text with a 28px line height</text>
          </Section>
          <Section title="Grid, min(), filter, ::before">
            <view className="n-grid">
              {[1, 2, 3, 4, 5, 6].map((item) => (
                <view key={item} className="s-item t-box" />
              ))}
            </view>
            <view className="t-box n-min" />
            <view className="t-box c-hex n-grey" />
            <view className="t-box n-stops" />
            <text className="t-label n-quote">before and after</text>
          </Section>
          <Section title="::before and ::after boxes">
            <view className="row w-row">
              <text className="t-label">between</text>
            </view>
            <view className="t-box w-badge" />
          </Section>
          <Section title="Blur, backdrop-filter, path()">
            <view className="t-wrap">
              <view className="t-box w-blur" />
              <view className="t-box w-path" />
              <view className="t-box w-ring" />
            </view>
            <view className="w-stage">
              <text className="t-label">Sharp text behind the glass panel</text>
              <view className="w-glass" />
            </view>
          </Section>
          <Section title="Web only: native ignores these">
            <view className="t-wrap">
              {gaps.map(([name, label]) => (
                <view key={name} className="stack">
                  <view className={`t-box ${name}`} />
                  <text className="t-label">{label}</text>
                </view>
              ))}
            </view>
            {textGaps.map(([name, label]) => (
              <text key={name} className={`x-text ${name}`}>{`${label}: the quick brown fox jumps over the lazy dog`}</text>
            ))}
          </Section>
          <Animations />
          <Toggles />

          <Section title="Colors and var()">
            <Swatches names={['c-hex', 'c-rgb', 'c-hsl', 'c-hwb', 'c-oklch', 'c-lab', 'c-mix', 'c-fallback']} />
          </Section>
          <Section title="Units and sizing">
            <Swatches names={['u-calc', 'u-clamp', 'u-min', 'u-rem', 'u-ratio']} />
            <text className="t-label">Known gap: u-min mixes px and %, so its width is ignored</text>
          </Section>
          <Section title="Border, radius, opacity, display">
            <Swatches names={['b-border', 'b-radius', 'b-fade', 'b-hide']} />
            <text className="t-label">b-hide must show no box</text>
          </Section>
          <Section title="Text">
            {['x-bold', 'x-center', 'x-right', 'x-upper', 'x-italic', 'x-under'].map((name) => (
              <text key={name} className={`x-text ${name}`}>{name}</text>
            ))}
          </Section>

          <Section title="Flex and position">
            <view className="f-bar">
              <view className="f-dot" />
              <view className="f-dot f-end" />
              <view className="f-dot" />
            </view>
            <view className="row">
              <view className="f-grow" />
              <view className="f-dot" />
            </view>
            <view className="p-parent">
              <view className="f-dot p-child" />
            </view>
          </Section>

          <Section title="Selectors">
            <text className="t-label">Boxes 1, 3, 5 blue; 4 red; 1 has a border; 5 is round</text>
            <view className="t-wrap s-list">
              <view className="s-item" />
              <view className="s-item" />
              <view className="s-item" />
              <view className="s-item s-skip" />
              <view className="s-item" />
            </view>
            <text className="t-label">:is is green, nesting is orange</text>
            <view className="t-wrap s-nest">
              <view className="t-box s-is" />
              <view className="t-box s-inner" />
            </view>
          </Section>

          <Section title="Layers and queries">
            <text className="t-label">layer and supports: green. media: blue portrait, orange landscape. container: green. scheme: follows system theme</text>
            <Swatches names={['l-test', 'q-supports', 'q-media', 'q-scheme']} />
            <view className="q-host">
              <view className="t-box q-cont" />
            </view>
          </Section>

          <Section title="Clipping (overflow + radius)">
            <text className="t-label">Red bar must be cut at the rounded grey edge</text>
            <view className="k-clip">
              <view className="k-big" />
            </view>
            <image className="logo b-radius" src={logo} />
          </Section>

          <Section title="Clip, mask, transform">
            <text className="t-label">circle, rounded inset, triangle, fade, rotate, skew, skewX, matrix</text>
            <view className="t-wrap">
              {['e-clip', 'e-inset', 'e-poly', 'e-mask', 'e-transform', 'e-skew', 'e-skew-x', 'e-matrix'].map((name) => (
                <view key={name} className="stack">
                  <view className={`t-box ${name}`} />
                  <text className="t-label">{name}</text>
                </view>
              ))}
            </view>
          </Section>

        </view>
      </scroll>
    </view>
  )
}
