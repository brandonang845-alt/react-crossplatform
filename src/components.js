import { createElement, useMemo, useRef, useState } from 'react'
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
  const [windowState, setWindowState] = useState({ offset: 0, viewport: 800, start: 0, end: -1 })
  const lastRange = useRef({ start: 0, end: -1, viewport: 800 })
  const scrollEventStep = itemHeight > 0 && !onScroll ? itemHeight : undefined

  const variableMetrics = useMemo(() => {
    if (typeof getItemSize !== 'function') return null
    const offsets = new Array(data.length)
    const sizes = new Array(data.length)
    let total = 0
    for (let i = 0; i < data.length; i++) {
      const size = variableMetrics.sizes[i]
      offsets[i] = total
      sizes[i] = size
      total += size
    }
    return { offsets, sizes, total }
  }, [data, getItemSize])

  const computeVariableRange = (nextOffset, nextViewport) => {
    const { offsets, sizes, total } = variableMetrics
    const len = offsets.length
    if (len === 0) return { offsets, sizes, total, startIndex: 0, endIndex: 0 }
    const viewEnd = nextOffset + nextViewport
    let lo = 0
    let hi = len - 1
    while (lo < hi) {
      const mid = (lo + hi) >> 1
      if (offsets[mid] + sizes[mid] < nextOffset) lo = mid + 1
      else hi = mid
    }
    let startIndex = lo
    lo = startIndex
    hi = len
    while (lo < hi) {
      const mid = (lo + hi) >> 1
      if (offsets[mid] < viewEnd) lo = mid + 1
      else hi = mid
    }
    let endIndex = lo
    startIndex = Math.max(0, startIndex - overscan)
    endIndex = Math.min(len, endIndex + overscan)
    return { offsets, sizes, total, startIndex, endIndex }
  }

  const handleScroll = (event) => {
    const nextOffset = Math.max(0, horizontal ? event.x ?? 0 : event.y ?? 0)
    const nextViewport = horizontal ? event.width ?? lastRange.current.viewport : event.height ?? lastRange.current.viewport
    if (typeof getItemSize === 'function') {
      const { startIndex, endIndex } = computeVariableRange(nextOffset, nextViewport)
      if (
        startIndex !== lastRange.current.start ||
        endIndex !== lastRange.current.end ||
        nextViewport !== lastRange.current.viewport
      ) {
        lastRange.current = { start: startIndex, end: endIndex, viewport: nextViewport }
        setWindowState({ offset: nextOffset, viewport: nextViewport, start: startIndex, end: endIndex })
      }
    } else if (itemHeight > 0) {
      const count = Math.min(data.length, Math.ceil(nextViewport / itemHeight) + overscan * 2)
      const startIndex = data.length === 0 ? 0 : Math.max(0, Math.min(Math.floor(nextOffset / itemHeight) - overscan, data.length - count))
      const endIndex = startIndex + count
      if (
        startIndex !== lastRange.current.start ||
        endIndex !== lastRange.current.end ||
        nextViewport !== lastRange.current.viewport
      ) {
        lastRange.current = { start: startIndex, end: endIndex, viewport: nextViewport }
        setWindowState({ offset: nextOffset, viewport: nextViewport, start: startIndex, end: endIndex })
      }
    }
    onScroll?.(event)
  }

  if (typeof getItemSize === 'function') {
    const { offsets, total, startIndex, endIndex } = computeVariableRange(windowState.offset, windowState.viewport)
    lastRange.current = { start: startIndex, end: endIndex, viewport: windowState.viewport }
    const items = []
    for (let i = startIndex; i < endIndex; i++) {
      const size = getItemSize(data[i], i)
      const posStyle = horizontal
        ? { position: 'absolute', left: offsets[i], top: 0, bottom: 0, width: size }
        : { position: 'absolute', top: offsets[i], left: 0, right: 0, height: size }
      items.push(createElement(View, { key: i, style: posStyle }, renderItem(data[i], i)))
    }
    const containerStyle = horizontal
      ? { position: 'relative', width: total, height: '100%' }
      : { position: 'relative', height: total, width: '100%' }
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
      { ...props, horizontal, onScroll: handleScroll, scrollEventStep },
      createElement(
        View,
        { style: containerStyle },
        data.map((item, index) => createElement(View, { key: index }, renderItem(item, index)))
      )
    )
  }

  const count = Math.min(data.length, Math.ceil(windowState.viewport / itemHeight) + overscan * 2)
  const start = data.length === 0 ? 0 : Math.max(0, Math.min(Math.floor(windowState.offset / itemHeight) - overscan, data.length - count))
  const end = start + count
  lastRange.current = { start, end, viewport: windowState.viewport }
  const total = data.length * itemHeight
  const containerStyle = horizontal
    ? { position: 'relative', width: total, height: '100%' }
    : { position: 'relative', height: total, width: '100%' }
  const rows = []
  if (count > 0) {
    const baseSlot = start % count
    for (let slot = 0; slot < count; slot++) {
      const index = start + ((slot - baseSlot + count) % count)
      const posStyle = horizontal
        ? { position: 'absolute', left: index * itemHeight, top: 0, bottom: 0, width: itemHeight }
        : { position: 'absolute', top: index * itemHeight, left: 0, right: 0, height: itemHeight }
      rows.push(createElement(View, { key: slot, style: posStyle }, renderItem(data[index], index)))
    }
  }
  return createElement(
    Scroll,
    { ...props, horizontal, onScroll: handleScroll, scrollEventStep },
    createElement(View, { style: containerStyle }, rows)
  )
}
