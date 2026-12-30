import { jsx as base, jsxs as baseMany, Fragment } from 'react/jsx-runtime'
import { Link, NavLink } from 'react-router'
import { View, Scroll, TextBox, Switch, Checkbox, Image, WebView } from 'rcx/primitives'
import { Button, List } from './components.js'
import { Text } from './text.js'

const tags = {
  view: View,
  text: Text,
  scroll: Scroll,
  textbox: TextBox,
  switch: Switch,
  checkbox: Checkbox,
  button: Button,
  list: List,
  image: Image,
  webview: WebView
}

const supported = Object.keys(tags).map((name) => `<${name}>`).join(', ')

function resolve(type) {
  if (type === Link || type === NavLink) throw new Error('<Link> and <NavLink> are not supported. Use <text href>')
  if (typeof type !== 'string') return type
  if (!Object.hasOwn(tags, type)) throw new Error(`<${type}> is not supported. Use ${supported}`)
  return tags[type]
}

export { Fragment }
export const jsx = (type, props, key) => base(resolve(type), props, key)
export const jsxs = (type, props, key) => baseMany(resolve(type), props, key)
