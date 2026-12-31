const tag = /^\s*<(\/?)((web|native|ssr)-(only|import))>\s*$/

export function platformBlocks(target) {
  const platform = target === 'web' ? 'web' : target === 'ssr' ? 'ssr' : 'native'
  return {
    name: 'platform-blocks',
    transform(code, id) {
      if (!/\.[jt]sx?$/.test(id) || id.includes('node_modules')) return
      const hasSsrImport = /^\s*<ssr-import>\s*$/m.test(code)
      const keep = (side, kind) =>
        platform === 'native'
          ? side === 'native'
          : platform === 'web'
            ? side === 'web'
            : side === 'ssr' || (side === 'web' && !(kind === 'import' && hasSsrImport))
      let open = null
      const lines = code.split('\n').map((line, index) => {
        const match = tag.exec(line)
        if (!match) return open && !keep(open.side, open.kind) ? '' : line
        const [, closing, name, side, kind] = match
        if (closing ? open?.name !== name : open) throw new Error(`${id}:${index + 1} unexpected <${closing}${name}>`)
        if (closing) open = null
        else open = { name, side, kind }
        return ''
      })
      if (open) throw new Error(`${id}: <${open.name}> is never closed`)
      return { code: lines.join('\n'), map: null }
    }
  }
}
