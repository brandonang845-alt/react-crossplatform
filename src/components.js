import { createElement, useState } from 'react'
import { View, Text, Scroll } from 'rcx/primitives'

export function Button({
  children,
  onPress,
  onClick,
  disabled = false,
  className = '',
  textClassName = '',
  style,
  accessibilityRole = 'button',
  accessibilityState,
  ...props
}) {
  return createElement(
    View,
    {
      ...props,
      className: `rcx-button ${disabled ? 'rcx-button-disabled ' : ''}${className}`.trim(),
      onPress: disabled ? undefined : onPress,
      onClick: disabled ? undefined : onClick,
      disabled,
      accessibilityRole,
      accessibilityState: { disabled, ...accessibilityState },
      style
    },
    createElement(Text, { className: `rcx-button-text ${textClassName}`.trim() }, children)
  )
}

export function List({
  data,
  renderItem,
  itemHeight,
  getItemSize,
  horizontal = false,
  overscan = 3,
  onScroll,
  ...props
}) {
  const [offset, setOffset] = useState(0)
  const [viewport, setViewport] = useState(800)

  const handleScroll = (event) => {
    setOffset(horizontal ? event.x ?? 0 : event.y ?? 0)
    setViewport(horizontal ? event.width ?? 800 : event.height ?? 800)
    onScroll?.(event)
  }

  if (typeof getItemSize === 'function') {
    const offsets = new Array(data.length)
    let total = 0
    for (let i = 0; i < data.length; i++) {
      offsets[i] = total
      total += getItemSize(data[i], i)
    }
    const end = offset + viewport
    let startIndex = 0
    while (startIndex < data.length && offsets[startIndex] + getItemSize(data[startIndex], startIndex) < offset) {
      startIndex++
    }
    let endIndex = startIndex
    while (endIndex < data.length && offsets[endIndex] < end) {
      endIndex++
    }
    startIndex = Math.max(0, startIndex - overscan)
    endIndex = Math.min(data.length, endIndex + overscan)
    const items = []
    for (let i = startIndex; i < endIndex; i++) {
      const size = getItemSize(data[i], i)
      const posStyle = horizontal
        ? { position: 'absolute', left: offsets[i], top: 0, bottom: 0, width: size }
        : { position: 'absolute', top: offsets[i], left: 0, right: 0, height: size }
      items.push(createElement(View, { key: i, style: posStyle }, renderItem(data[i], i)))
    }
    const containerStyle = horizontal ? { width: total } : { height: total }
    return createElement(
      Scroll,
      { ...props, horizontal, onScroll: handleScroll },
      createElement(View, { style: containerStyle }, items)
    )
  }

  if (!(itemHeight > 0)) {
    const containerStyle = horizontal ? { display: 'flex', flexDirection: 'row' } : { display: 'flex', flexDirection: 'column' }
    return createElement(
      Scroll,
      { ...props, horizontal, onScroll: handleScroll },
      createElement(
        View,
        { style: containerStyle },
        data.map((item, index) => createElement(View, { key: index }, renderItem(item, index)))
      )
    )
  }

  const count = Math.min(data.length, Math.ceil(viewport / itemHeight) + overscan * 2)
  const start = Math.max(0, Math.min(Math.floor(offset / itemHeight) - overscan, data.length - count))
  const rows = []
  for (let index = start; index < start + count; index++) rows[index % count] = index
  const containerStyle = horizontal ? { width: data.length * itemHeight } : { height: data.length * itemHeight }
  return createElement(
    Scroll,
    { ...props, horizontal, onScroll: handleScroll },
    createElement(
      View,
      { style: containerStyle },
      rows.map((index, slot) => {
        const posStyle = horizontal
          ? { position: 'absolute', left: index * itemHeight, top: 0, bottom: 0, width: itemHeight }
          : { position: 'absolute', top: index * itemHeight, left: 0, right: 0, height: itemHeight }
        return createElement(View, { key: slot, style: posStyle }, renderItem(data[index], index))
      })
    )
  )
}
