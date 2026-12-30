import { createElement } from 'react'
import { useHref, useInRouterContext, useLinkClickHandler } from 'react-router'
import { Text as Primitive } from 'rcx/primitives'

const external = /^([a-z][a-z0-9+.-]*:|\/\/)/i

function RouterText({ href, onClick, ...props }) {
  const navigate = useLinkClickHandler(href, { target: props.target })
  const resolved = useHref(href)
  return createElement(Primitive, {
    ...props,
    href: resolved,
    onClick(event) {
      onClick?.(event)
      if (!event.defaultPrevented) navigate(event)
    }
  })
}

export function Text(props) {
  if (props.headingRank !== undefined && ![1, 2, 3, 4, 5, 6].includes(props.headingRank)) {
    throw new Error('headingRank must be a number from 1 to 6')
  }
  const inRouter = useInRouterContext()
  const internal = typeof props.href === 'string' && !external.test(props.href)
  return createElement(inRouter && internal ? RouterText : Primitive, props)
}
