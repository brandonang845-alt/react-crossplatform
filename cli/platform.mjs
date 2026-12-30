const tag = /^\s*<(\/?)((web|native)-(only|import))>\s*$/

export function platformBlocks(target) {
  const platform = target === 'web' ? 'web' : 'native'
  return {
    name: 'platform-blocks',
    transform(code, id) {
      if (!/\.[jt]sx?$/.test(id) || id.includes('node_modules')) return
      let open = null
      const lines = code.split('\n').map((line, index) => {
        const match = tag.exec(line)
        if (!match) return !open || open.side === platform ? line : ''
        const [, closing, name, side] = match
        if (closing ? open?.name !== name : open) throw new Error(`${id}:${index + 1} unexpected <${closing}${name}>`)
        open = closing ? null : { name, side }
        return ''
      })
      if (open) throw new Error(`${id}: <${open.name}> is never closed`)
      return { code: lines.join('\n'), map: null }
    }
  }
}
