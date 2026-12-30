const React = require('react')
const skip = () => {}
module.exports = Object.assign({}, React, { useEffect: skip, useLayoutEffect: skip, useInsertionEffect: skip })
