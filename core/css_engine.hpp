#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <list>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rcx::css {

enum StateFlags : uint8_t {
  StateNone = 0,
  StateActive = 1 << 0,
  StateFocus = 1 << 1,
  StateDisabled = 1 << 2,
  StateHover = 1 << 3,
  StateChecked = 1 << 4,
  StateFocusWithin = 1 << 5,
  StateFocusVisible = 1 << 6,
  StateVisited = 1 << 7,
};

struct Viewport {
  float width = 0.0f;
  float height = 0.0f;
  bool darkMode = false;
  bool prefersReducedMotion = false;
  bool canHover = false;
  bool finePointer = false;

  bool operator==(const Viewport& o) const {
    return width == o.width && height == o.height && darkMode == o.darkMode &&
           prefersReducedMotion == o.prefersReducedMotion &&
           canHover == o.canHover && finePointer == o.finePointer;
  }
};

struct ElementInfo {
  std::string tag;
  std::string id;
  std::vector<std::string> classes;
  std::unordered_map<std::string, std::string> attributes;
  uint8_t state = StateNone;
  const ElementInfo* parent = nullptr;
  const ElementInfo* prevSibling = nullptr;
  bool hasNextSibling = false;
  int siblingIndex = -1;
  int siblingCount = -1;
  int siblingsOfType = -1;
  float containerWidth = -1.0f;
  float containerHeight = -1.0f;
  std::string containerName;
  bool isEmpty = false;
};

enum class PseudoElement : uint8_t {
  None,
  Before,
  After,
  Other,
};

struct MediaClause {
  bool negated = false;
  bool hasMinWidth = false;
  float minWidth = 0.0f;
  bool minWidthExclusive = false;
  bool hasMaxWidth = false;
  float maxWidth = 0.0f;
  bool maxWidthExclusive = false;
  bool hasMinHeight = false;
  float minHeight = 0.0f;
  bool minHeightExclusive = false;
  bool hasMaxHeight = false;
  float maxHeight = 0.0f;
  bool maxHeightExclusive = false;
  bool hasColorScheme = false;
  bool prefersDark = false;
  bool hasOrientation = false;
  bool landscape = false;
  bool hasMinAspectRatio = false;
  float minAspectRatio = 0.0f;
  bool hasMaxAspectRatio = false;
  float maxAspectRatio = 0.0f;
  bool hasReducedMotion = false;
  bool reducedMotion = false;
  bool hasHover = false;
  bool hoverVal = false;
  bool hasPointer = false;
  bool pointerFine = false;
  std::string mediaType;
  bool valid = true;

  bool empty() const {
    return !hasMinWidth && !hasMaxWidth && !hasMinHeight && !hasMaxHeight &&
           !hasColorScheme && !hasOrientation && !hasMinAspectRatio &&
           !hasMaxAspectRatio && !hasReducedMotion && !hasHover && !hasPointer &&
           mediaType.empty();
  }

  bool matchesRaw(const Viewport& vp) const {
    if (!mediaType.empty() && mediaType != "all" && mediaType != "screen") return false;
    if (hasMinWidth && (minWidthExclusive ? vp.width <= minWidth : vp.width < minWidth)) return false;
    if (hasMaxWidth && (maxWidthExclusive ? vp.width >= maxWidth : vp.width > maxWidth)) return false;
    if (hasMinHeight && (minHeightExclusive ? vp.height <= minHeight : vp.height < minHeight)) return false;
    if (hasMaxHeight && (maxHeightExclusive ? vp.height >= maxHeight : vp.height > maxHeight)) return false;
    if (hasColorScheme && vp.darkMode != prefersDark) return false;
    if (hasOrientation) {
      bool isLandscape = vp.width >= vp.height;
      if (isLandscape != landscape) return false;
    }
    if ((hasMinAspectRatio || hasMaxAspectRatio) && vp.height > 0.0f) {
      float ar = vp.width / vp.height;
      if (hasMinAspectRatio && ar < minAspectRatio) return false;
      if (hasMaxAspectRatio && ar > maxAspectRatio) return false;
    }
    if (hasReducedMotion && vp.prefersReducedMotion != reducedMotion) return false;
    if (hasHover && vp.canHover != hoverVal) return false;
    if (hasPointer && vp.finePointer != pointerFine) return false;
    return true;
  }

  bool matches(const Viewport& vp) const {
    if (!valid) return false;
    if (empty()) return true;
    return negated ? !matchesRaw(vp) : matchesRaw(vp);
  }
};

struct MediaQuery {
  std::vector<MediaClause> clauses;

  bool empty() const { return clauses.empty(); }

  bool matches(const Viewport& vp) const {
    if (clauses.empty()) return true;
    for (const auto& c : clauses) {
      if (c.matches(vp)) return true;
    }
    return false;
  }
};

inline bool mediaGroupsMatch(const std::vector<MediaQuery>& groups, const Viewport& vp) {
  for (const auto& g : groups) {
    if (!g.matches(vp)) return false;
  }
  return true;
}

enum class Combinator : uint8_t {
  None,
  Descendant,
  Child,
  Adjacent,
  Sibling,
};

struct AttributeMatcher {
  enum class Op : uint8_t { Exists, Equals, Includes, DashMatch, Prefix, Suffix, Substring };
  std::string name;
  std::string value;
  Op op = Op::Exists;
  bool caseInsensitive = false;
};

struct NthFormula {
  int a = 0;
  int b = 0;
  bool matches(int index1Based) const {
    if (a == 0) return index1Based == b;
    int diff = index1Based - b;
    if (diff % a != 0) return false;
    int n = diff / a;
    return n >= 0;
  }
};

struct Specificity {
  uint32_t ids = 0;
  uint32_t classes = 0;
  uint32_t types = 0;

  bool operator<(const Specificity& o) const {
    if (ids != o.ids) return ids < o.ids;
    if (classes != o.classes) return classes < o.classes;
    return types < o.types;
  }
};

struct SelectorPart;

struct FunctionalPseudo {
  enum class Kind : uint8_t { Not, Is, Where };
  Kind kind = Kind::Is;
  std::vector<std::vector<SelectorPart>> branches;
};

struct SelectorPart {
  bool universal = false;
  std::string tag;
  std::string id;
  std::vector<std::string> classes;
  std::vector<AttributeMatcher> attributes;
  uint8_t requiredState = StateNone;
  bool firstChild = false;
  bool lastChild = false;
  bool onlyChild = false;
  bool firstOfType = false;
  bool lastOfType = false;
  bool onlyOfType = false;
  bool isEmpty = false;
  bool isRoot = false;
  bool isEnabled = false;
  bool isLink = false;
  std::vector<NthFormula> nthChild;
  std::vector<NthFormula> nthLastChild;
  std::vector<NthFormula> nthOfType;
  std::vector<NthFormula> nthLastOfType;
  std::vector<std::string> customPseudos;
  std::vector<FunctionalPseudo> functionals;
  Combinator combinator = Combinator::None;
};

struct Declaration {
  std::string property;
  std::string value;
  bool important = false;
};

struct CssValue {
  enum class Kind { Keyword, Number, Percent, Color, Unsupported };

  Kind kind = Kind::Keyword;
  float number = 0.0f;
  std::string raw;
  bool important = false;

  bool isNumber() const { return kind == Kind::Number; }
  bool isString() const { return kind != Kind::Number && kind != Kind::Unsupported; }
};

struct KeyframeStop {
  float offset = 0.0f;
  std::vector<Declaration> declarations;
};

struct KeyframesRule {
  std::string name;
  std::vector<KeyframeStop> stops;
};

struct FontFaceRule {
  std::string fontFamily;
  std::string src;
  std::string fontWeight;
  std::string fontStyle;
  std::vector<Declaration> declarations;
};

struct StyleCondition {
  std::string property;
  std::string value;
};

struct ContainerQuery {
  std::string name;
  MediaQuery condition;
  std::vector<StyleCondition> styleConditions;
};

struct Rule {
  std::vector<SelectorPart> chain;
  PseudoElement pseudo = PseudoElement::None;
  std::string pseudoName;
  std::vector<MediaQuery> mediaGroups;
  std::vector<ContainerQuery> containerGroups;
  int layerIndex = -1;
  Specificity specificity;
  size_t order = 0;
  std::vector<Declaration> variables;
  std::vector<Declaration> declarations;
};

struct MediaRootVariables {
  std::vector<MediaQuery> mediaGroups;
  size_t order = 0;
  std::vector<Declaration> declarations;
  bool hasRootFontSize = false;
  std::string rootFontSizeValue;
};

struct Stylesheet {
  static constexpr size_t kDefaultMaxCacheEntries = 4096;

  float rootFontSize = 16.0f;
  float fontScale = 1.0f;
  size_t nextRuleOrder = 0;
  size_t maxCacheEntries = kDefaultMaxCacheEntries;
  std::unordered_map<std::string, Declaration> variables;
  std::vector<MediaRootVariables> mediaVariables;
  std::vector<Rule> rules;
  std::unordered_map<std::string, KeyframesRule> keyframes;
  std::vector<FontFaceRule> fontFaces;
  std::vector<std::string> layerOrder;

  int ensureLayer(const std::string& name) {
    if (name.empty()) return -1;
    for (size_t i = 0; i < layerOrder.size(); ++i) {
      if (layerOrder[i] == name) return static_cast<int>(i);
    }
    layerOrder.push_back(name);
    return static_cast<int>(layerOrder.size() - 1);
  }

  std::unordered_map<std::string, std::vector<size_t>> rulesById;
  std::unordered_map<std::string, std::vector<size_t>> rulesByClass;
  std::unordered_map<std::string, std::vector<size_t>> rulesByTag;
  std::vector<size_t> universalRules;

  size_t anonLayerCounter = 0;

  std::vector<std::string> warnings;

  using ResolvedMap = std::unordered_map<std::string, CssValue>;
  mutable std::shared_ptr<std::mutex> cacheMutex = std::make_shared<std::mutex>();
  mutable Viewport cachedViewport;
  mutable bool cacheValid = false;
  mutable std::list<std::pair<std::string, ResolvedMap>> cacheList;
  mutable std::unordered_map<std::string, std::list<std::pair<std::string, ResolvedMap>>::iterator> cache;

  void invalidateCacheUnlocked() const {
    cache.clear();
    cacheList.clear();
    cacheValid = false;
  }

  void invalidateCache() const {
    std::lock_guard<std::mutex> lock(*cacheMutex);
    invalidateCacheUnlocked();
  }

  bool cacheTryGet(const std::string& key, ResolvedMap& out) const {
    std::lock_guard<std::mutex> lock(*cacheMutex);
    auto it = cache.find(key);
    if (it == cache.end()) return false;
    cacheList.splice(cacheList.begin(), cacheList, it->second);
    out = it->second->second;
    return true;
  }

  void cachePut(const std::string& key, const ResolvedMap& val) const {
    if (maxCacheEntries == 0) return;
    std::lock_guard<std::mutex> lock(*cacheMutex);
    auto it = cache.find(key);
    if (it != cache.end()) {
      it->second->second = val;
      cacheList.splice(cacheList.begin(), cacheList, it->second);
      return;
    }
    while (cacheList.size() >= maxCacheEntries) {
      cache.erase(cacheList.back().first);
      cacheList.pop_back();
    }
    cacheList.emplace_front(key, val);
    cache[key] = cacheList.begin();
  }

  void buildIndex() {
    rulesById.clear();
    rulesByClass.clear();
    rulesByTag.clear();
    universalRules.clear();
    invalidateCache();

    for (size_t i = 0; i < rules.size(); ++i) {
      const auto& chain = rules[i].chain;
      if (chain.empty()) continue;
      const SelectorPart& target = chain.back();
      if (!target.id.empty()) {
        rulesById[target.id].push_back(i);
      } else if (!target.classes.empty()) {
        rulesByClass[target.classes[0]].push_back(i);
      } else if (!target.tag.empty()) {
        rulesByTag[target.tag].push_back(i);
      } else {
        universalRules.push_back(i);
      }
    }
  }
};

inline std::string trim(const std::string& s) {
  size_t a = 0;
  while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  size_t b = s.size();
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  return s.substr(a, b - a);
}

inline std::string toLower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

inline std::string toCamelCase(const std::string& prop) {
  std::string out;
  out.reserve(prop.size());
  bool upper = false;
  for (char c : prop) {
    if (c == '-') {
      upper = true;
    } else if (upper) {
      out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
      upper = false;
    } else {
      out.push_back(c);
    }
  }
  return out;
}

inline std::vector<std::string> splitDelim(const std::string& s, char delim) {
  std::vector<std::string> out;
  std::string cur;
  int parenDepth = 0;
  int bracketDepth = 0;
  char quote = 0;

  for (size_t i = 0; i < s.size(); ++i) {
    char ch = s[i];
    if (quote) {
      cur.push_back(ch);
      if (ch == '\\' && i + 1 < s.size()) cur.push_back(s[++i]);
      else if (ch == quote) quote = 0;
      continue;
    }
    if (ch == '"' || ch == '\'') {
      quote = ch;
      cur.push_back(ch);
    } else if (ch == '(') {
      ++parenDepth;
      cur.push_back(ch);
    } else if (ch == ')') {
      if (parenDepth > 0) --parenDepth;
      cur.push_back(ch);
    } else if (ch == '[') {
      ++bracketDepth;
      cur.push_back(ch);
    } else if (ch == ']') {
      if (bracketDepth > 0) --bracketDepth;
      cur.push_back(ch);
    } else if (ch == delim && parenDepth == 0 && bracketDepth == 0) {
      out.push_back(cur);
      cur.clear();
    } else {
      cur.push_back(ch);
    }
  }
  if (!cur.empty()) out.push_back(cur);
  return out;
}

inline std::vector<std::string> splitWords(const std::string& s) {
  std::vector<std::string> words;
  std::string cur;
  int depth = 0;
  char quote = 0;

  for (size_t i = 0; i < s.size(); ++i) {
    unsigned char ch = static_cast<unsigned char>(s[i]);
    if (quote) {
      cur.push_back(static_cast<char>(ch));
      if (ch == '\\' && i + 1 < s.size()) cur.push_back(s[++i]);
      else if (static_cast<char>(ch) == quote) quote = 0;
      continue;
    }
    if (ch == '"' || ch == '\'') {
      quote = static_cast<char>(ch);
      cur.push_back(static_cast<char>(ch));
    } else if (ch == '(') {
      ++depth;
      cur.push_back(static_cast<char>(ch));
    } else if (ch == ')') {
      if (depth > 0) --depth;
      cur.push_back(static_cast<char>(ch));
    } else if (std::isspace(ch) && depth == 0) {
      if (!cur.empty()) {
        words.push_back(cur);
        cur.clear();
      }
    } else {
      cur.push_back(static_cast<char>(ch));
    }
  }
  if (!cur.empty()) words.push_back(cur);
  return words;
}

inline size_t findMatchingBrace(const std::string& s, size_t openPos) {
  int depth = 0;
  char quote = 0;
  for (size_t i = openPos; i < s.size(); ++i) {
    char ch = s[i];
    if (quote) {
      if (ch == '\\' && i + 1 < s.size()) ++i;
      else if (ch == quote) quote = 0;
      continue;
    }
    if (ch == '"' || ch == '\'') quote = ch;
    else if (ch == '{') ++depth;
    else if (ch == '}') {
      --depth;
      if (depth == 0) return i;
    }
  }
  return std::string::npos;
}

inline size_t findMatchingParen(const std::string& s, size_t openPos) {
  int depth = 0;
  char quote = 0;
  for (size_t i = openPos; i < s.size(); ++i) {
    char ch = s[i];
    if (quote) {
      if (ch == '\\' && i + 1 < s.size()) ++i;
      else if (ch == quote) quote = 0;
      continue;
    }
    if (ch == '"' || ch == '\'') quote = ch;
    else if (ch == '(') ++depth;
    else if (ch == ')') {
      --depth;
      if (depth == 0) return i;
    }
  }
  return std::string::npos;
}

inline size_t findMatchingBracket(const std::string& s, size_t openPos) {
  int depth = 0;
  char quote = 0;
  for (size_t i = openPos; i < s.size(); ++i) {
    char ch = s[i];
    if (quote) {
      if (ch == '\\' && i + 1 < s.size()) ++i;
      else if (ch == quote) quote = 0;
      continue;
    }
    if (ch == '"' || ch == '\'') quote = ch;
    else if (ch == '[') ++depth;
    else if (ch == ']') {
      --depth;
      if (depth == 0) return i;
    }
  }
  return std::string::npos;
}

inline std::string stripComments(const std::string& css) {
  std::string out;
  out.reserve(css.size());
  size_t i = 0;
  char quote = 0;
  while (i < css.size()) {
    if (quote) {
      out.push_back(css[i]);
      if (css[i] == '\\' && i + 1 < css.size()) out.push_back(css[++i]);
      else if (css[i] == quote) quote = 0;
      ++i;
      continue;
    }
    if (css[i] == '"' || css[i] == '\'') {
      quote = css[i];
      out.push_back(css[i++]);
    } else if (i + 1 < css.size() && css[i] == '/' && css[i + 1] == '*') {
      size_t end = css.find("*/", i + 2);
      if (end == std::string::npos) break;
      i = end + 2;
    } else {
      out.push_back(css[i++]);
    }
  }
  return out;
}

inline std::string toHexByte(int v) {
  v = std::max(0, std::min(255, v));
  std::ostringstream oss;
  oss << std::hex << std::setfill('0') << std::setw(2) << v;
  return oss.str();
}

inline std::string normalizeHex(const std::string& raw) {
  if (raw.empty() || raw[0] != '#') return "";
  std::string h = toLower(raw.substr(1));
  auto isHex = [](const std::string& s) {
    return std::all_of(s.begin(), s.end(), [](unsigned char c) {
      return std::isxdigit(c) != 0;
    });
  };
  if (!isHex(h)) return "";

  if (h.size() == 3 || h.size() == 4) {
    std::string expanded;
    for (char c : h) {
      expanded.push_back(c);
      expanded.push_back(c);
    }
    h = expanded;
  }
  if (h.size() == 6) h += "ff";
  if (h.size() != 8) return "";
  return "#" + h;
}

inline std::string normalizeRgb(const std::string& raw) {
  std::string s = toLower(trim(raw));
  bool hasAlpha = s.rfind("rgba(", 0) == 0;
  if (!hasAlpha && s.rfind("rgb(", 0) != 0) return "";
  size_t open = s.find('(');
  size_t close = s.rfind(')');
  if (open == std::string::npos || close == std::string::npos || close <= open) return "";

  std::string inner = s.substr(open + 1, close - open - 1);
  std::replace(inner.begin(), inner.end(), '/', ' ');
  std::replace(inner.begin(), inner.end(), ',', ' ');
  auto parts = splitWords(inner);
  if (parts.size() < 3) return "";

  auto parseChan = [](const std::string& tok, int& out) -> bool {
    char* end = nullptr;
    float v = std::strtof(tok.c_str(), &end);
    if (end == tok.c_str() || !std::isfinite(v)) return false;
    if (*end == '%') v = v * 2.55f;
    out = static_cast<int>(std::lround(v));
    return true;
  };

  int r = 0, g = 0, b = 0, a = 255;
  if (!parseChan(parts[0], r) || !parseChan(parts[1], g) || !parseChan(parts[2], b)) return "";
  if (parts.size() >= 4) {
    char* end = nullptr;
    float av = std::strtof(parts[3].c_str(), &end);
    if (end == parts[3].c_str() || !std::isfinite(av)) return "";
    if (*end == '%') av /= 100.0f;
    a = static_cast<int>(std::lround(av * 255.0f));
  }
  return "#" + toHexByte(r) + toHexByte(g) + toHexByte(b) + toHexByte(a);
}

inline std::string normalizeHsl(const std::string& raw) {
  std::string s = toLower(trim(raw));
  bool hasAlpha = s.rfind("hsla(", 0) == 0;
  if (!hasAlpha && s.rfind("hsl(", 0) != 0) return "";
  size_t open = s.find('(');
  size_t close = s.rfind(')');
  if (open == std::string::npos || close == std::string::npos || close <= open) return "";

  std::string inner = s.substr(open + 1, close - open - 1);
  std::replace(inner.begin(), inner.end(), '/', ' ');
  std::replace(inner.begin(), inner.end(), ',', ' ');
  auto parts = splitWords(inner);
  if (parts.size() < 3) return "";

  char* end = nullptr;
  float h = std::strtof(parts[0].c_str(), &end);
  if (end == parts[0].c_str() || !std::isfinite(h)) return "";
  float sat = std::strtof(parts[1].c_str(), &end) / 100.0f;
  float lig = std::strtof(parts[2].c_str(), &end) / 100.0f;
  float alpha = 1.0f;
  if (parts.size() >= 4) {
    alpha = std::strtof(parts[3].c_str(), &end);
    if (*end == '%') alpha /= 100.0f;
  }

  h = std::fmod(h, 360.0f);
  if (h < 0) h += 360.0f;
  sat = std::max(0.0f, std::min(1.0f, sat));
  lig = std::max(0.0f, std::min(1.0f, lig));

  float c = (1.0f - std::fabs(2.0f * lig - 1.0f)) * sat;
  float x = c * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
  float m = lig - c / 2.0f;
  float rf = 0, gf = 0, bf = 0;
  if (h < 60) { rf = c; gf = x; }
  else if (h < 120) { rf = x; gf = c; }
  else if (h < 180) { gf = c; bf = x; }
  else if (h < 240) { gf = x; bf = c; }
  else if (h < 300) { rf = x; bf = c; }
  else { rf = c; bf = x; }

  return "#" + toHexByte(static_cast<int>(std::lround((rf + m) * 255.0f))) +
         toHexByte(static_cast<int>(std::lround((gf + m) * 255.0f))) +
         toHexByte(static_cast<int>(std::lround((bf + m) * 255.0f))) +
         toHexByte(static_cast<int>(std::lround(alpha * 255.0f)));
}

inline std::string normalizeColor(const std::string& raw) {
  std::string v = toLower(trim(raw));
  if (v == "transparent") return "#00000000";
  if (!v.empty() && v[0] == '#') return normalizeHex(v);
  if (v.rfind("rgb(", 0) == 0 || v.rfind("rgba(", 0) == 0) return normalizeRgb(v);
  if (v.rfind("hsl(", 0) == 0 || v.rfind("hsla(", 0) == 0) return normalizeHsl(v);
  return "";
}

inline std::string resolveVariablesImpl(
    const std::string& raw,
    const std::unordered_map<std::string, std::string>& vars,
    std::unordered_set<std::string>& visiting,
    bool& hitCycle,
    int depth) {
  if (depth > 16) {
    hitCycle = true;
    return raw;
  }
  std::string out;
  out.reserve(raw.size());

  size_t i = 0;
  while (i < raw.size()) {
    bool isVar = (i + 4 <= raw.size()) &&
                 std::tolower(static_cast<unsigned char>(raw[i])) == 'v' &&
                 std::tolower(static_cast<unsigned char>(raw[i + 1])) == 'a' &&
                 std::tolower(static_cast<unsigned char>(raw[i + 2])) == 'r' &&
                 raw[i + 3] == '(' &&
                 (i == 0 || !(std::isalnum(static_cast<unsigned char>(raw[i - 1])) || raw[i - 1] == '-' || raw[i - 1] == '_'));
    if (!isVar) {
      out.push_back(raw[i++]);
      continue;
    }

    size_t open = i + 3;
    size_t close = findMatchingParen(raw, open);
    if (close == std::string::npos) {
      out.append(raw.substr(i));
      break;
    }

    std::string inner = raw.substr(open + 1, close - open - 1);
    size_t comma = std::string::npos;
    int pdepth = 0;
    for (size_t k = 0; k < inner.size(); ++k) {
      if (inner[k] == '(') ++pdepth;
      else if (inner[k] == ')' && pdepth > 0) --pdepth;
      else if (inner[k] == ',' && pdepth == 0) { comma = k; break; }
    }

    std::string name = trim(comma == std::string::npos ? inner : inner.substr(0, comma));
    std::string fallback = comma == std::string::npos ? "" : trim(inner.substr(comma + 1));

    auto it = vars.find(name);
    if (it != vars.end()) {
      if (visiting.find(name) != visiting.end()) {
        hitCycle = true;
        if (!fallback.empty()) {
          bool fbCycle = false;
          out.append(resolveVariablesImpl(fallback, vars, visiting, fbCycle, depth + 1));
        } else {
          out.append(raw.substr(i, close - i + 1));
        }
      } else {
        visiting.insert(name);
        bool subCycle = false;
        std::string expanded = resolveVariablesImpl(it->second, vars, visiting, subCycle, depth + 1);
        visiting.erase(name);
        if (subCycle) {
          if (!fallback.empty()) {
            bool fbCycle = false;
            out.append(resolveVariablesImpl(fallback, vars, visiting, fbCycle, depth + 1));
          } else {
            hitCycle = true;
            out.append(raw.substr(i, close - i + 1));
          }
        } else {
          out.append(std::move(expanded));
        }
      }
    } else if (!fallback.empty()) {
      bool fbCycle = false;
      out.append(resolveVariablesImpl(fallback, vars, visiting, fbCycle, depth + 1));
      if (fbCycle) hitCycle = true;
    } else {
      out.append(raw.substr(i, close - i + 1));
    }
    i = close + 1;
  }
  return out;
}

inline std::string resolveVariables(
    const std::string& raw,
    const std::unordered_map<std::string, std::string>& vars,
    int depth = 0) {
  std::unordered_set<std::string> visiting;
  bool hitCycle = false;
  return resolveVariablesImpl(raw, vars, visiting, hitCycle, depth);
}

inline bool isInheritableProperty(const std::string& prop) {
  static const std::unordered_set<std::string> kInheritable = {
      "color", "font-size", "font-family", "font-weight", "font-style",
      "line-height", "letter-spacing", "text-align", "text-transform",
      "visibility", "direction", "white-space", "word-spacing",
  };
  return kInheritable.count(prop) > 0;
}

struct MathEval {
  const std::string& s;
  size_t pos = 0;
  float baseFontSize;
  float rootFontSize;
  float fontScale;
  Viewport vp;
  float parentLength = -1.0f;
  bool ok = true;

  void skipWs() {
    while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos;
  }

  float parseExpr() {
    float val = parseTerm();
    while (ok) {
      skipWs();
      if (pos < s.size() && s[pos] == '+') { ++pos; val += parseTerm(); }
      else if (pos < s.size() && s[pos] == '-') { ++pos; val -= parseTerm(); }
      else break;
    }
    return val;
  }

  float parseTerm() {
    float val = parseFactor();
    while (ok) {
      skipWs();
      if (pos < s.size() && s[pos] == '*') { ++pos; val *= parseFactor(); }
      else if (pos < s.size() && s[pos] == '/') {
        ++pos;
        float denom = parseFactor();
        if (denom == 0.0f) { ok = false; return 0.0f; }
        val /= denom;
      } else break;
    }
    return val;
  }

  float parseFunctionCall(const std::string& fn) {
    if (pos >= s.size() || s[pos] != '(') { ok = false; return 0.0f; }
    size_t close = findMatchingParen(s, pos);
    if (close == std::string::npos) { ok = false; return 0.0f; }
    std::string inner = s.substr(pos + 1, close - pos - 1);
    pos = close + 1;

    auto evalSub = [&](const std::string& expr, float& res) -> bool {
      MathEval sub{expr, 0, baseFontSize, rootFontSize, fontScale, vp, parentLength, true};
      res = sub.parseExpr();
      sub.skipWs();
      return sub.ok && sub.pos == expr.size() && std::isfinite(res);
    };

    float res = 0.0f;
    if (fn == "calc") {
      if (!evalSub(inner, res)) { ok = false; return 0.0f; }
      return res;
    }
    if (fn == "min" || fn == "max" || fn == "clamp") {
      auto args = splitDelim(inner, ',');
      if (args.empty()) { ok = false; return 0.0f; }
      std::vector<float> vals;
      vals.reserve(args.size());
      for (const auto& a : args) {
        float x = 0.0f;
        if (!evalSub(a, x)) { ok = false; return 0.0f; }
        vals.push_back(x);
      }
      if (fn == "min") return *std::min_element(vals.begin(), vals.end());
      if (fn == "max") return *std::max_element(vals.begin(), vals.end());
      if (vals.size() == 3) return std::max(vals[0], std::min(vals[1], vals[2]));
    }
    if (fn == "abs" || fn == "round" || fn == "floor" || fn == "ceil" || fn == "sqrt" ||
        fn == "sin" || fn == "cos" || fn == "tan") {
      if (!evalSub(inner, res)) { ok = false; return 0.0f; }
      if (fn == "abs") return std::fabs(res);
      if (fn == "round") return std::round(res);
      if (fn == "floor") return std::floor(res);
      if (fn == "ceil") return std::ceil(res);
      if (fn == "sqrt") { if (res < 0.0f) { ok = false; return 0.0f; } return std::sqrt(res); }
      if (fn == "sin") return std::sin(res);
      if (fn == "cos") return std::cos(res);
      if (fn == "tan") return std::tan(res);
    }
    if (fn == "pow" || fn == "mod") {
      auto args = splitDelim(inner, ',');
      if (args.size() != 2) { ok = false; return 0.0f; }
      float a = 0.0f, b = 0.0f;
      if (!evalSub(args[0], a) || !evalSub(args[1], b)) { ok = false; return 0.0f; }
      if (fn == "pow") return std::pow(a, b);
      if (b == 0.0f) { ok = false; return 0.0f; }
      return std::fmod(a, b);
    }
    ok = false;
    return 0.0f;
  }

  float parseFactor() {
    skipWs();
    if (pos >= s.size()) { ok = false; return 0.0f; }
    if (s[pos] == '(') {
      ++pos;
      float val = parseExpr();
      skipWs();
      if (pos >= s.size() || s[pos] != ')') { ok = false; return 0.0f; }
      ++pos;
      return val;
    }
    if (s[pos] == '-') { ++pos; return -parseFactor(); }
    if (s[pos] == '+') { ++pos; return parseFactor(); }

    if (std::isalpha(static_cast<unsigned char>(s[pos]))) {
      size_t start = pos;
      while (pos < s.size() && std::isalpha(static_cast<unsigned char>(s[pos]))) ++pos;
      std::string fn = toLower(s.substr(start, pos - start));
      if (pos < s.size() && s[pos] == '(') {
        return parseFunctionCall(fn);
      }
      ok = false;
      return 0.0f;
    }

    const char* begin = s.c_str() + pos;
    char* end = nullptr;
    float num = std::strtof(begin, &end);
    if (end == begin || !std::isfinite(num)) { ok = false; return 0.0f; }
    pos = static_cast<size_t>(end - s.c_str());

    if (pos < s.size() && s[pos] == '%') {
      ++pos;
      if (parentLength >= 0.0f) return num * (parentLength / 100.0f);
      ok = false;
      return 0.0f;
    }
    size_t ustart = pos;
    while (pos < s.size() && std::isalpha(static_cast<unsigned char>(s[pos]))) ++pos;
    std::string unit = toLower(s.substr(ustart, pos - ustart));
    if (unit.empty() || unit == "px" || unit == "dp") return num;
    if (unit == "sp") return num * fontScale;
    if (unit == "pt") return num * (4.0f / 3.0f);
    if (unit == "rem") return num * rootFontSize;
    if (unit == "em") return num * baseFontSize;
    if (unit == "vw") return num * (vp.width / 100.0f);
    if (unit == "vh") return num * (vp.height / 100.0f);
    if (unit == "vmin") return num * (std::min(vp.width, vp.height) / 100.0f);
    if (unit == "vmax") return num * (std::max(vp.width, vp.height) / 100.0f);
    if (unit == "svw" || unit == "lvw" || unit == "dvw") return num * (vp.width / 100.0f);
    if (unit == "svh" || unit == "lvh" || unit == "dvh") return num * (vp.height / 100.0f);
    if (unit == "in") return num * 96.0f;
    if (unit == "cm") return num * (96.0f / 2.54f);
    if (unit == "mm") return num * (96.0f / 25.4f);
    if (unit == "q") return num * (96.0f / 101.6f);
    if (unit == "ch" || unit == "ex") return num * baseFontSize * 0.5f;
    if (unit == "lh") return num * baseFontSize * 1.2f;
    if (unit == "rlh") return num * rootFontSize * 1.2f;
    if (unit == "deg") return num;
    if (unit == "grad") return num * 0.9f;
    if (unit == "rad") return num * (180.0f / 3.14159265358979323846f);
    if (unit == "turn") return num * 360.0f;
    if (unit == "ms") return num;
    if (unit == "s") return num * 1000.0f;
    ok = false;
    return 0.0f;
  }
};

inline bool evalMathFunction(
    const std::string& raw,
    float baseFontSize,
    float rootFontSize,
    float fontScale,
    const Viewport& vp,
    float& out,
    float parentLength = -1.0f) {
  std::string v = trim(raw);
  size_t open = v.find('(');
  if (open == std::string::npos || v.back() != ')') return false;
  std::string fn = toLower(v.substr(0, open));
  if (fn != "calc" && fn != "min" && fn != "max" && fn != "clamp" &&
      fn != "abs" && fn != "round" && fn != "floor" && fn != "ceil" &&
      fn != "sqrt" && fn != "pow" && fn != "mod" &&
      fn != "sin" && fn != "cos" && fn != "tan") return false;

  MathEval ev{v, open, baseFontSize, rootFontSize, fontScale, vp, parentLength, true};
  float res = ev.parseFunctionCall(fn);
  ev.skipWs();
  if (ev.ok && ev.pos == v.size() && std::isfinite(res)) {
    out = res;
    return true;
  }
  return false;
}

inline CssValue parseValue(
    const std::string& prop,
    const std::string& rawInput,
    float baseFontSize,
    float rootFontSize,
    float fontScale = 1.0f,
    const Viewport& vp = {},
    float parentLength = -1.0f) {
  std::string v = trim(rawInput);
  CssValue out;
  out.raw = v;

  if (v.empty()) {
    out.kind = CssValue::Kind::Unsupported;
    return out;
  }

  if (prop == "font-weight") {
    std::string lw = toLower(v);
    if (lw == "bold") { out.kind = CssValue::Kind::Number; out.number = 700.0f; out.raw = "700"; return out; }
    if (lw == "normal") { out.kind = CssValue::Kind::Number; out.number = 400.0f; out.raw = "400"; return out; }
  }

  std::string hex = normalizeColor(v);
  if (!hex.empty()) {
    out.kind = CssValue::Kind::Color;
    out.raw = hex;
    return out;
  }

  float scale = (prop == "font-size") ? fontScale : 1.0f;
  float mathResult = 0.0f;
  if (evalMathFunction(v, baseFontSize, rootFontSize, fontScale, vp, mathResult, parentLength)) {
    out.kind = CssValue::Kind::Number;
    out.number = mathResult * scale;
    out.raw = std::to_string(out.number);
    return out;
  }

  const char* begin = v.c_str();
  char* end = nullptr;
  float num = std::strtof(begin, &end);
  if (end != begin && std::isfinite(num)) {
    std::string unit = toLower(trim(std::string(end)));
    if (unit.empty() || unit == "px" || unit == "dp") {
      out.kind = CssValue::Kind::Number; out.number = num * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "sp") {
      out.kind = CssValue::Kind::Number; out.number = num * fontScale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "pt") {
      out.kind = CssValue::Kind::Number; out.number = num * (4.0f / 3.0f) * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "rem") {
      out.kind = CssValue::Kind::Number; out.number = num * rootFontSize * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "em") {
      out.kind = CssValue::Kind::Number; out.number = num * baseFontSize * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "vw") {
      out.kind = CssValue::Kind::Number; out.number = num * (vp.width / 100.0f) * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "vh") {
      out.kind = CssValue::Kind::Number; out.number = num * (vp.height / 100.0f) * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "vmin") {
      out.kind = CssValue::Kind::Number; out.number = num * (std::min(vp.width, vp.height) / 100.0f) * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "vmax") {
      out.kind = CssValue::Kind::Number; out.number = num * (std::max(vp.width, vp.height) / 100.0f) * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "svw" || unit == "lvw" || unit == "dvw") {
      out.kind = CssValue::Kind::Number; out.number = num * (vp.width / 100.0f) * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "svh" || unit == "lvh" || unit == "dvh") {
      out.kind = CssValue::Kind::Number; out.number = num * (vp.height / 100.0f) * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "in") {
      out.kind = CssValue::Kind::Number; out.number = num * 96.0f * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "cm") {
      out.kind = CssValue::Kind::Number; out.number = num * (96.0f / 2.54f) * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "mm") {
      out.kind = CssValue::Kind::Number; out.number = num * (96.0f / 25.4f) * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "q") {
      out.kind = CssValue::Kind::Number; out.number = num * (96.0f / 101.6f) * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "ch" || unit == "ex") {
      out.kind = CssValue::Kind::Number; out.number = num * baseFontSize * 0.5f * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "lh") {
      out.kind = CssValue::Kind::Number; out.number = num * baseFontSize * 1.2f * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "rlh") {
      out.kind = CssValue::Kind::Number; out.number = num * rootFontSize * 1.2f * scale; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "deg") {
      out.kind = CssValue::Kind::Number; out.number = num; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "grad") {
      out.kind = CssValue::Kind::Number; out.number = num * 0.9f; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "rad") {
      out.kind = CssValue::Kind::Number; out.number = num * (180.0f / 3.14159265358979323846f); out.raw = std::to_string(out.number); return out;
    }
    if (unit == "turn") {
      out.kind = CssValue::Kind::Number; out.number = num * 360.0f; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "ms") {
      out.kind = CssValue::Kind::Number; out.number = num; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "s") {
      out.kind = CssValue::Kind::Number; out.number = num * 1000.0f; out.raw = std::to_string(out.number); return out;
    }
    if (unit == "%") {
      if (prop == "font-size" && parentLength >= 0.0f) {
        out.kind = CssValue::Kind::Number;
        out.number = num * (parentLength / 100.0f) * scale;
        out.raw = std::to_string(out.number);
        return out;
      }
      out.kind = CssValue::Kind::Percent; out.number = num; out.raw = v; return out;
    }
    out.kind = CssValue::Kind::Keyword;
    return out;
  }

  out.kind = CssValue::Kind::Keyword;
  return out;
}

inline std::vector<std::pair<std::string, std::string>> expandBox(
    const std::string& propPrefix,
    const std::string& propSuffix,
    const std::vector<std::string>& parts) {
  const std::string& t = parts[0];
  const std::string& r = parts.size() > 1 ? parts[1] : t;
  const std::string& b = parts.size() > 2 ? parts[2] : t;
  const std::string& l = parts.size() > 3 ? parts[3] : r;
  return {
      {propPrefix + "top" + propSuffix, t},
      {propPrefix + "right" + propSuffix, r},
      {propPrefix + "bottom" + propSuffix, b},
      {propPrefix + "left" + propSuffix, l},
  };
}

inline bool looksLikeLengthToken(const std::string& tok) {
  if (tok.empty()) return false;
  std::string lt = toLower(tok);
  if (std::isdigit(static_cast<unsigned char>(lt[0])) || lt[0] == '.' ||
      ((lt[0] == '+' || lt[0] == '-') && lt.size() > 1 &&
       (std::isdigit(static_cast<unsigned char>(lt[1])) || lt[1] == '.'))) {
    return true;
  }
  return lt.rfind("calc(", 0) == 0 || lt.rfind("min(", 0) == 0 ||
         lt.rfind("max(", 0) == 0 || lt.rfind("clamp(", 0) == 0;
}

inline bool looksLikeColorToken(const std::string& tok) {
  if (tok.empty()) return false;
  std::string lt = toLower(tok);
  return lt[0] == '#' || lt == "transparent" || lt == "currentcolor" ||
         lt.rfind("rgb(", 0) == 0 || lt.rfind("rgba(", 0) == 0 ||
         lt.rfind("hsl(", 0) == 0 || lt.rfind("hsla(", 0) == 0 ||
         lt.rfind("color(", 0) == 0 || lt.rfind("oklch(", 0) == 0 ||
         lt.rfind("oklab(", 0) == 0 || lt.rfind("lab(", 0) == 0 ||
         lt.rfind("lch(", 0) == 0 || lt.rfind("hwb(", 0) == 0 ||
         lt.rfind("color-mix(", 0) == 0;
}

inline std::vector<std::pair<std::string, std::string>> expandShorthand(
    const std::string& prop,
    const std::string& value) {
  auto parts = splitWords(value);
  if (parts.empty()) return {};

  if (prop == "margin" || prop == "padding") return expandBox(prop + "-", "", parts);
  if (prop == "inset") return expandBox("", "", parts);
  if (prop == "margin-inline") {
    return {{"margin-left", parts[0]}, {"margin-right", parts.size() > 1 ? parts[1] : parts[0]}};
  }
  if (prop == "margin-block") {
    return {{"margin-top", parts[0]}, {"margin-bottom", parts.size() > 1 ? parts[1] : parts[0]}};
  }
  if (prop == "padding-inline") {
    return {{"padding-left", parts[0]}, {"padding-right", parts.size() > 1 ? parts[1] : parts[0]}};
  }
  if (prop == "padding-block") {
    return {{"padding-top", parts[0]}, {"padding-bottom", parts.size() > 1 ? parts[1] : parts[0]}};
  }
  if (prop == "margin-inline-start") return {{"margin-left", value}};
  if (prop == "margin-inline-end") return {{"margin-right", value}};
  if (prop == "margin-block-start") return {{"margin-top", value}};
  if (prop == "margin-block-end") return {{"margin-bottom", value}};
  if (prop == "padding-inline-start") return {{"padding-left", value}};
  if (prop == "padding-inline-end") return {{"padding-right", value}};
  if (prop == "padding-block-start") return {{"padding-top", value}};
  if (prop == "padding-block-end") return {{"padding-bottom", value}};
  if (prop == "gap") {
    const std::string& row = parts[0];
    const std::string& col = parts.size() > 1 ? parts[1] : row;
    return {{"row-gap", row}, {"column-gap", col}};
  }
  if (prop == "place-items") {
    return {{"align-items", parts[0]}, {"justify-items", parts.size() > 1 ? parts[1] : parts[0]}};
  }
  if (prop == "place-content") {
    return {{"align-content", parts[0]}, {"justify-content", parts.size() > 1 ? parts[1] : parts[0]}};
  }
  if (prop == "overflow" && parts.size() >= 2) {
    return {{"overflow-x", parts[0]}, {"overflow-y", parts[1]}};
  }
  if (prop == "border-radius" && parts.size() > 1) {
    const std::string& tl = parts[0];
    const std::string& tr = parts.size() > 1 ? parts[1] : tl;
    const std::string& br = parts.size() > 2 ? parts[2] : tl;
    const std::string& bl = parts.size() > 3 ? parts[3] : tr;
    return {
        {"border-top-left-radius", tl},
        {"border-top-right-radius", tr},
        {"border-bottom-right-radius", br},
        {"border-bottom-left-radius", bl},
    };
  }
  if (prop == "border-width" && parts.size() > 1) return expandBox("border-", "-width", parts);
  if (prop == "border-color" && parts.size() > 1) return expandBox("border-", "-color", parts);
  if (prop == "border-style" && parts.size() > 1) return expandBox("border-", "-style", parts);
  if (prop == "background") {
    std::string lv = toLower(trim(value));
    if (lv.find("gradient(") != std::string::npos || lv.find("url(") != std::string::npos) {
      std::vector<std::pair<std::string, std::string>> out = {{"background-image", value}};
      for (const auto& p : parts) {
        if (looksLikeColorToken(p)) {
          out.push_back({"background-color", p});
          break;
        }
      }
      return out;
    }
    return {{"background-color", value}};
  }
  if (prop == "flex") {
    std::string first = toLower(parts[0]);
    if (first == "none") return {{"flex-grow", "0"}, {"flex-shrink", "0"}, {"flex-basis", "auto"}};
    if (first == "auto") return {{"flex-grow", "1"}, {"flex-shrink", "1"}, {"flex-basis", "auto"}};
    if (first == "initial") return {{"flex-grow", "0"}, {"flex-shrink", "1"}, {"flex-basis", "auto"}};
    auto isPlainNumber = [](const std::string& p) {
      return !p.empty() && std::all_of(p.begin(), p.end(), [](unsigned char c) { return std::isdigit(c) != 0 || c == '.'; });
    };
    std::string grow = "1", shrink = "1", basis = "0%";
    int numIdx = 0;
    for (const auto& p : parts) {
      if (isPlainNumber(p)) { if (numIdx == 0) grow = p; else if (numIdx == 1) shrink = p; ++numIdx; }
      else basis = p;
    }
    return {{"flex-grow", grow}, {"flex-shrink", shrink}, {"flex-basis", basis}};
  }
  if (prop == "flex-flow") {
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& p : parts) out.push_back({p.find("wrap") != std::string::npos ? "flex-wrap" : "flex-direction", p});
    return out;
  }
  if (prop == "border" || prop == "border-top" || prop == "border-right" ||
      prop == "border-bottom" || prop == "border-left" || prop == "outline") {
    std::string prefix = prop;
    std::vector<std::pair<std::string, std::string>> out;
    bool hasWidth = false, hasStyle = false, hasColor = false;
    for (const auto& p : parts) {
      std::string lp = toLower(p);
      if (looksLikeLengthToken(p) && !hasWidth) {
        out.push_back({prefix + "-width", p});
        hasWidth = true;
      } else if (looksLikeColorToken(p) && !hasColor) {
        out.push_back({prefix + "-color", p});
        hasColor = true;
      } else if (!hasStyle && lp.find("var(") == std::string::npos) {
        out.push_back({prefix + "-style", lp});
        hasStyle = true;
      } else if (!hasWidth && lp.find("var(") != std::string::npos) {
        out.push_back({prefix + "-width", p});
        hasWidth = true;
      } else {
        out.push_back({prefix + "-color", p});
        hasColor = true;
      }
    }
    return out;
  }
  return {{prop, value}};
}

inline bool parseMediaLength(const std::string& raw, float rootFontSize, float& outPx) {
  std::string v = trim(raw);
  char* end = nullptr;
  float num = std::strtof(v.c_str(), &end);
  if (end == v.c_str() || !std::isfinite(num)) return false;
  std::string unit = toLower(trim(std::string(end)));
  if (unit.empty() || unit == "px" || unit == "dp" || unit == "sp") { outPx = num; return true; }
  if (unit == "pt") { outPx = num * (4.0f / 3.0f); return true; }
  if (unit == "in") { outPx = num * 96.0f; return true; }
  if (unit == "cm") { outPx = num * (96.0f / 2.54f); return true; }
  if (unit == "mm") { outPx = num * (96.0f / 25.4f); return true; }
  if (unit == "rem" || unit == "em") { outPx = num * rootFontSize; return true; }
  return false;
}

inline bool parseAspectRatio(const std::string& raw, float& out) {
  std::string s = trim(raw);
  size_t slash = s.find('/');
  if (slash != std::string::npos) {
    float num = std::strtof(trim(s.substr(0, slash)).c_str(), nullptr);
    float den = std::strtof(trim(s.substr(slash + 1)).c_str(), nullptr);
    if (den <= 0.0f || !std::isfinite(num) || !std::isfinite(den)) return false;
    out = num / den;
    return true;
  }
  char* end = nullptr;
  float val = std::strtof(s.c_str(), &end);
  if (end == s.c_str() || !std::isfinite(val) || val <= 0.0f) return false;
  out = val;
  return true;
}

inline void applyRangeBound(
    MediaClause& mc,
    const std::string& dim,
    const std::string& op,
    float px) {
  bool isWidth = (dim == "width");
  if (op == ">=" || op == ">") {
    bool excl = (op == ">");
    if (isWidth) { mc.hasMinWidth = true; mc.minWidth = px; mc.minWidthExclusive = excl; }
    else { mc.hasMinHeight = true; mc.minHeight = px; mc.minHeightExclusive = excl; }
  } else if (op == "<=" || op == "<") {
    bool excl = (op == "<");
    if (isWidth) { mc.hasMaxWidth = true; mc.maxWidth = px; mc.maxWidthExclusive = excl; }
    else { mc.hasMaxHeight = true; mc.maxHeight = px; mc.maxHeightExclusive = excl; }
  } else if (op == "=") {
    if (isWidth) {
      mc.hasMinWidth = true; mc.minWidth = px; mc.minWidthExclusive = false;
      mc.hasMaxWidth = true; mc.maxWidth = px; mc.maxWidthExclusive = false;
    } else {
      mc.hasMinHeight = true; mc.minHeight = px; mc.minHeightExclusive = false;
      mc.hasMaxHeight = true; mc.maxHeight = px; mc.maxHeightExclusive = false;
    }
  }
}

inline std::string flipRangeOp(const std::string& op) {
  if (op == "<") return ">";
  if (op == "<=") return ">=";
  if (op == ">") return "<";
  if (op == ">=") return "<=";
  return op;
}

inline MediaClause parseMediaClause(const std::string& raw, float rootFontSize) {
  MediaClause mc;
  std::string h = toLower(trim(raw));
  if (h.rfind("not ", 0) == 0) {
    mc.negated = true;
    h = trim(h.substr(4));
  } else if (h.rfind("only ", 0) == 0) {
    h = trim(h.substr(5));
  }

  size_t firstParen = h.find('(');
  std::string prefix = trim(firstParen == std::string::npos ? h : h.substr(0, firstParen));
  if (!prefix.empty()) {
    auto pw = splitWords(prefix);
    if (!pw.empty() && pw[0] != "and") {
      mc.mediaType = pw[0];
    }
  }

  bool sawFeature = false;
  size_t pos = 0;
  while (pos < h.size()) {
    size_t open = h.find('(', pos);
    if (open == std::string::npos) break;
    size_t close = findMatchingParen(h, open);
    if (close == std::string::npos) break;
    std::string expr = trim(h.substr(open + 1, close - open - 1));
    pos = close + 1;

    size_t colon = expr.find(':');
    if (colon != std::string::npos) {
      std::string key = trim(expr.substr(0, colon));
      std::string val = trim(expr.substr(colon + 1));
      float px = 0.0f;
      if (key == "min-width" && parseMediaLength(val, rootFontSize, px)) {
        mc.hasMinWidth = true; mc.minWidth = px; mc.minWidthExclusive = false; sawFeature = true;
      } else if (key == "max-width" && parseMediaLength(val, rootFontSize, px)) {
        mc.hasMaxWidth = true; mc.maxWidth = px; mc.maxWidthExclusive = false; sawFeature = true;
      } else if (key == "min-height" && parseMediaLength(val, rootFontSize, px)) {
        mc.hasMinHeight = true; mc.minHeight = px; mc.minHeightExclusive = false; sawFeature = true;
      } else if (key == "max-height" && parseMediaLength(val, rootFontSize, px)) {
        mc.hasMaxHeight = true; mc.maxHeight = px; mc.maxHeightExclusive = false; sawFeature = true;
      } else if (key == "prefers-color-scheme") {
        if (val == "dark") { mc.hasColorScheme = true; mc.prefersDark = true; sawFeature = true; }
        else if (val == "light") { mc.hasColorScheme = true; mc.prefersDark = false; sawFeature = true; }
      } else if (key == "orientation") {
        if (val == "landscape") { mc.hasOrientation = true; mc.landscape = true; sawFeature = true; }
        else if (val == "portrait") { mc.hasOrientation = true; mc.landscape = false; sawFeature = true; }
      } else if (key == "min-aspect-ratio") {
        float ar = 0.0f;
        if (parseAspectRatio(val, ar)) { mc.hasMinAspectRatio = true; mc.minAspectRatio = ar; sawFeature = true; }
      } else if (key == "max-aspect-ratio") {
        float ar = 0.0f;
        if (parseAspectRatio(val, ar)) { mc.hasMaxAspectRatio = true; mc.maxAspectRatio = ar; sawFeature = true; }
      } else if (key == "aspect-ratio") {
        float ar = 0.0f;
        if (parseAspectRatio(val, ar)) { mc.hasMinAspectRatio = true; mc.minAspectRatio = ar; mc.hasMaxAspectRatio = true; mc.maxAspectRatio = ar; sawFeature = true; }
      } else if (key == "prefers-reduced-motion") {
        if (val == "reduce") { mc.hasReducedMotion = true; mc.reducedMotion = true; sawFeature = true; }
        else if (val == "no-preference") { mc.hasReducedMotion = true; mc.reducedMotion = false; sawFeature = true; }
      } else if (key == "hover") {
        if (val == "hover") { mc.hasHover = true; mc.hoverVal = true; sawFeature = true; }
        else if (val == "none") { mc.hasHover = true; mc.hoverVal = false; sawFeature = true; }
      } else if (key == "pointer") {
        if (val == "fine") { mc.hasPointer = true; mc.pointerFine = true; sawFeature = true; }
        else if (val == "coarse" || val == "none") { mc.hasPointer = true; mc.pointerFine = false; sawFeature = true; }
      }
      continue;
    }

    std::vector<std::string> tokens;
    size_t ti = 0;
    while (ti < expr.size()) {
      while (ti < expr.size() && std::isspace(static_cast<unsigned char>(expr[ti]))) ++ti;
      if (ti >= expr.size()) break;
      if (expr[ti] == '<' || expr[ti] == '>' || expr[ti] == '=') {
        size_t start = ti;
        ++ti;
        if (ti < expr.size() && expr[ti] == '=') ++ti;
        tokens.push_back(expr.substr(start, ti - start));
      } else {
        size_t start = ti;
        while (ti < expr.size() && !std::isspace(static_cast<unsigned char>(expr[ti])) &&
               expr[ti] != '<' && expr[ti] != '>' && expr[ti] != '=') ++ti;
        tokens.push_back(expr.substr(start, ti - start));
      }
    }
    for (size_t k = 0; k + 2 < tokens.size(); k += 2) {
      const std::string& lhs = tokens[k];
      const std::string& op = tokens[k + 1];
      const std::string& rhs = tokens[k + 2];
      float px = 0.0f;
      if ((lhs == "width" || lhs == "height") && parseMediaLength(rhs, rootFontSize, px)) {
        applyRangeBound(mc, lhs, op, px);
        sawFeature = true;
      } else if ((rhs == "width" || rhs == "height") && parseMediaLength(lhs, rootFontSize, px)) {
        applyRangeBound(mc, rhs, flipRangeOp(op), px);
        sawFeature = true;
      }
    }
  }
  if (firstParen != std::string::npos && !sawFeature) mc.valid = false;
  return mc;
}

inline MediaQuery parseMediaQuery(const std::string& header, float rootFontSize = 16.0f) {
  MediaQuery mq;
  std::string h = trim(header);
  if (toLower(h).rfind("@media", 0) == 0) h = trim(h.substr(6));
  for (const auto& part : splitDelim(h, ',')) {
    MediaClause mc = parseMediaClause(part, rootFontSize);
    if (!mc.empty() || !mc.valid) mq.clauses.push_back(mc);
  }
  return mq;
}

inline bool isIdentChar(char c) {
  unsigned char uc = static_cast<unsigned char>(c);
  return std::isalnum(uc) != 0 || c == '-' || c == '_';
}

inline bool parseAttributeSelector(const std::string& raw, AttributeMatcher& out) {
  std::string s = trim(raw);
  if (s.empty()) return false;

  size_t i = 0;
  while (i < s.size() && isIdentChar(s[i])) ++i;
  if (i == 0) return false;
  out.name = toLower(s.substr(0, i));

  while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
  if (i == s.size()) {
    out.op = AttributeMatcher::Op::Exists;
    return true;
  }

  if (s[i] == '=') { out.op = AttributeMatcher::Op::Equals; ++i; }
  else if (i + 1 < s.size() && s[i + 1] == '=') {
    char p = s[i];
    if (p == '~') out.op = AttributeMatcher::Op::Includes;
    else if (p == '|') out.op = AttributeMatcher::Op::DashMatch;
    else if (p == '^') out.op = AttributeMatcher::Op::Prefix;
    else if (p == '$') out.op = AttributeMatcher::Op::Suffix;
    else if (p == '*') out.op = AttributeMatcher::Op::Substring;
    else return false;
    i += 2;
  } else {
    return false;
  }

  while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
  if (i >= s.size()) return false;

  if (s[i] == '"' || s[i] == '\'') {
    char q = s[i++];
    std::string val;
    while (i < s.size() && s[i] != q) {
      if (s[i] == '\\' && i + 1 < s.size()) ++i;
      val.push_back(s[i++]);
    }
    if (i >= s.size()) return false;
    ++i;
    out.value = std::move(val);
  } else {
    size_t start = i;
    while (i < s.size() && !std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    out.value = s.substr(start, i - start);
  }

  while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
  if (i < s.size()) {
    char flag = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
    if (flag == 'i') out.caseInsensitive = true;
    else if (flag != 's') return false;
  }
  return true;
}

inline bool parseNthFormula(const std::string& raw, NthFormula& out) {
  std::string s = toLower(trim(raw));
  if (s.empty()) return false;
  if (s == "odd") { out = {2, 1}; return true; }
  if (s == "even") { out = {2, 0}; return true; }

  std::string compact;
  for (char c : s) {
    if (!std::isspace(static_cast<unsigned char>(c))) compact.push_back(c);
  }

  size_t npos = compact.find('n');
  if (npos == std::string::npos) {
    char* end = nullptr;
    long v = std::strtol(compact.c_str(), &end, 10);
    if (end != compact.c_str() + compact.size()) return false;
    out = {0, static_cast<int>(v)};
    return true;
  }

  std::string aStr = compact.substr(0, npos);
  if (aStr.empty() || aStr == "+") out.a = 1;
  else if (aStr == "-") out.a = -1;
  else {
    char* end = nullptr;
    long v = std::strtol(aStr.c_str(), &end, 10);
    if (end != aStr.c_str() + aStr.size()) return false;
    out.a = static_cast<int>(v);
  }

  std::string bStr = compact.substr(npos + 1);
  if (bStr.empty()) {
    out.b = 0;
  } else {
    char* end = nullptr;
    long v = std::strtol(bStr.c_str(), &end, 10);
    if (end != bStr.c_str() + bStr.size()) return false;
    out.b = static_cast<int>(v);
  }
  return true;
}

inline bool parseSelectorChain(const std::string& rawSelector, std::vector<SelectorPart>& out, Specificity& spec);

inline bool parseCompoundSelector(const std::string& tok, SelectorPart& part, Specificity& spec) {
  if (tok.empty()) return false;
  size_t i = 0;

  while (i < tok.size()) {
    char ch = tok[i];
    if (ch == '*') {
      part.universal = true;
      ++i;
    } else if (ch == '#') {
      ++i;
      size_t start = i;
      while (i < tok.size() && isIdentChar(tok[i])) ++i;
      if (i == start) return false;
      part.id = tok.substr(start, i - start);
      spec.ids += 1;
    } else if (ch == '.') {
      ++i;
      size_t start = i;
      while (i < tok.size() && isIdentChar(tok[i])) ++i;
      if (i == start) return false;
      part.classes.push_back(tok.substr(start, i - start));
      spec.classes += 1;
    } else if (ch == '[') {
      size_t close = findMatchingBracket(tok, i);
      if (close == std::string::npos) return false;
      AttributeMatcher am;
      if (!parseAttributeSelector(tok.substr(i + 1, close - i - 1), am)) return false;
      part.attributes.push_back(std::move(am));
      spec.classes += 1;
      i = close + 1;
    } else if (ch == ':') {
      ++i;
      if (i < tok.size() && tok[i] == ':') {
        return false;
      }
      size_t start = i;
      while (i < tok.size() && isIdentChar(tok[i])) ++i;
      if (i == start) return false;
      std::string pseudo = toLower(tok.substr(start, i - start));

      if (i < tok.size() && tok[i] == '(') {
        size_t close = findMatchingParen(tok, i);
        if (close == std::string::npos) return false;
        std::string arg = trim(tok.substr(i + 1, close - i - 1));
        i = close + 1;

        if (pseudo == "nth-child" || pseudo == "nth-last-child" ||
            pseudo == "nth-of-type" || pseudo == "nth-last-of-type") {
          NthFormula nf;
          if (!parseNthFormula(arg, nf)) return false;
          if (pseudo == "nth-child") part.nthChild.push_back(nf);
          else if (pseudo == "nth-last-child") part.nthLastChild.push_back(nf);
          else if (pseudo == "nth-of-type") part.nthOfType.push_back(nf);
          else part.nthLastOfType.push_back(nf);
          spec.classes += 1;
        } else if (pseudo == "not" || pseudo == "is" || pseudo == "where") {
          FunctionalPseudo fp;
          fp.kind = (pseudo == "not") ? FunctionalPseudo::Kind::Not
                  : (pseudo == "is") ? FunctionalPseudo::Kind::Is
                  : FunctionalPseudo::Kind::Where;
          Specificity maxSpec;
          for (const auto& branch : splitDelim(arg, ',')) {
            std::vector<SelectorPart> bchain;
            Specificity bspec;
            if (!parseSelectorChain(trim(branch), bchain, bspec)) return false;
            if (maxSpec < bspec) maxSpec = bspec;
            fp.branches.push_back(std::move(bchain));
          }
          if (fp.branches.empty()) return false;
          if (fp.kind != FunctionalPseudo::Kind::Where) {
            spec.ids += maxSpec.ids;
            spec.classes += maxSpec.classes;
            spec.types += maxSpec.types;
          }
          part.functionals.push_back(std::move(fp));
        } else {
          return false;
        }
      } else {
        if (pseudo == "active") part.requiredState |= StateActive;
        else if (pseudo == "focus") part.requiredState |= StateFocus;
        else if (pseudo == "disabled") part.requiredState |= StateDisabled;
        else if (pseudo == "hover") part.requiredState |= StateHover;
        else if (pseudo == "checked") part.requiredState |= StateChecked;
        else if (pseudo == "focus-within") part.requiredState |= StateFocusWithin;
        else if (pseudo == "focus-visible") part.requiredState |= StateFocusVisible;
        else if (pseudo == "visited") part.requiredState |= StateVisited;
        else if (pseudo == "enabled") part.isEnabled = true;
        else if (pseudo == "link") part.isLink = true;
        else if (pseudo == "first-child") part.firstChild = true;
        else if (pseudo == "last-child") part.lastChild = true;
        else if (pseudo == "only-child") part.onlyChild = true;
        else if (pseudo == "first-of-type") part.firstOfType = true;
        else if (pseudo == "last-of-type") part.lastOfType = true;
        else if (pseudo == "only-of-type") part.onlyOfType = true;
        else if (pseudo == "empty") part.isEmpty = true;
        else if (pseudo == "root") part.isRoot = true;
        else part.customPseudos.push_back(pseudo);
        spec.classes += 1;
      }
    } else if (isIdentChar(ch) && part.tag.empty() && !part.universal && part.id.empty() &&
               part.classes.empty() && part.attributes.empty() && part.functionals.empty()) {
      size_t start = i;
      while (i < tok.size() && isIdentChar(tok[i])) ++i;
      part.tag = toLower(tok.substr(start, i - start));
      spec.types += 1;
    } else {
      return false;
    }
  }
  return part.universal || !part.tag.empty() || !part.id.empty() || !part.classes.empty() ||
         !part.attributes.empty() || part.requiredState != StateNone ||
         part.firstChild || part.lastChild || part.onlyChild ||
         part.firstOfType || part.lastOfType || part.onlyOfType ||
         part.isEmpty || part.isRoot || part.isEnabled || part.isLink ||
         !part.customPseudos.empty() || !part.nthChild.empty() ||
         !part.nthLastChild.empty() || !part.nthOfType.empty() ||
         !part.nthLastOfType.empty() || !part.functionals.empty();
}

inline bool extractPseudoElement(std::string& selector, PseudoElement& pseudo, uint8_t* trailingState = nullptr, std::string* pseudoName = nullptr) {
  pseudo = PseudoElement::None;
  if (pseudoName) pseudoName->clear();
  std::string s = trim(selector);
  uint8_t state = StateNone;

  bool stripped = true;
  while (stripped) {
    stripped = false;
    auto checkState = [&](const std::string& tok, uint8_t flag) {
      if (s.size() >= tok.size() && toLower(s.substr(s.size() - tok.size())) == tok) {
        size_t pos = s.size() - tok.size();
        std::string prefix = toLower(s.substr(0, pos));
        if (prefix.find("::") != std::string::npos ||
            prefix.find(":before") != std::string::npos || prefix.find(":after") != std::string::npos ||
            state != StateNone) {
          state |= flag;
          s = trim(s.substr(0, pos));
          stripped = true;
        }
      }
    };
    checkState(":hover", StateHover);
    checkState(":active", StateActive);
    checkState(":focus", StateFocus);
    checkState(":disabled", StateDisabled);
    checkState(":checked", StateChecked);
  }

  size_t dbl = s.rfind("::");
  if (dbl != std::string::npos) {
    size_t nameStart = dbl + 2;
    size_t nameEnd = nameStart;
    while (nameEnd < s.size() && isIdentChar(s[nameEnd])) ++nameEnd;
    if (nameEnd == s.size() && nameEnd > nameStart) {
      std::string pname = toLower(s.substr(nameStart, nameEnd - nameStart));
      if (pname == "before") pseudo = PseudoElement::Before;
      else if (pname == "after") pseudo = PseudoElement::After;
      else pseudo = PseudoElement::Other;
      if (pseudoName) *pseudoName = pname;
      s = trim(s.substr(0, dbl));
      if (s.empty()) s = "*";
      selector = s;
      if (trailingState) *trailingState = state;
      return true;
    }
  }

  auto stripSuffix = [&](const std::string& suf, PseudoElement pe, const char* pname) -> bool {
    if (s.size() >= suf.size() && toLower(s.substr(s.size() - suf.size())) == suf) {
      pseudo = pe;
      if (pseudoName) *pseudoName = pname;
      s = trim(s.substr(0, s.size() - suf.size()));
      if (s.empty()) s = "*";
      selector = s;
      if (trailingState) *trailingState = state;
      return true;
    }
    return false;
  };
  if (stripSuffix(":before", PseudoElement::Before, "before")) return true;
  if (stripSuffix(":after", PseudoElement::After, "after")) return true;
  return true;
}

inline bool parseSelectorChain(const std::string& rawSelector, std::vector<SelectorPart>& out, Specificity& spec) {
  out.clear();
  spec = {};

  size_t i = 0;
  Combinator pending = Combinator::None;
  bool sawSpace = false;

  while (i < rawSelector.size()) {
    while (i < rawSelector.size() && std::isspace(static_cast<unsigned char>(rawSelector[i]))) {
      sawSpace = true;
      ++i;
    }
    if (i >= rawSelector.size()) break;

    char ch = rawSelector[i];
    if (ch == '>' || ch == '+' || ch == '~') {
      pending = (ch == '>') ? Combinator::Child : (ch == '+') ? Combinator::Adjacent : Combinator::Sibling;
      sawSpace = false;
      ++i;
      continue;
    }

    size_t start = i;
    int pdepth = 0;
    int bdepth = 0;
    char quote = 0;
    while (i < rawSelector.size()) {
      char c = rawSelector[i];
      if (quote) {
        if (c == '\\' && i + 1 < rawSelector.size()) ++i;
        else if (c == quote) quote = 0;
        ++i;
        continue;
      }
      if (c == '"' || c == '\'') { quote = c; ++i; continue; }
      if (c == '(') { ++pdepth; ++i; continue; }
      if (c == ')') { if (pdepth > 0) --pdepth; ++i; continue; }
      if (c == '[') { ++bdepth; ++i; continue; }
      if (c == ']') { if (bdepth > 0) --bdepth; ++i; continue; }
      if (pdepth == 0 && bdepth == 0 &&
          (std::isspace(static_cast<unsigned char>(c)) || c == '>' || c == '+' || c == '~')) {
        break;
      }
      ++i;
    }

    std::string tok = rawSelector.substr(start, i - start);
    SelectorPart part;
    if (!out.empty()) {
      part.combinator = (pending != Combinator::None) ? pending : (sawSpace ? Combinator::Descendant : Combinator::Descendant);
    }
    pending = Combinator::None;
    sawSpace = false;

    if (!parseCompoundSelector(tok, part, spec)) return false;
    out.push_back(std::move(part));
  }
  return !out.empty();
}

inline int computeSiblingIndex1Based(const ElementInfo& el) {
  if (el.siblingIndex > 0) return el.siblingIndex;
  int idx = 1;
  for (const ElementInfo* p = el.prevSibling; p != nullptr; p = p->prevSibling) ++idx;
  return idx;
}

inline bool matchesAttribute(const ElementInfo& el, const AttributeMatcher& am) {
  std::string actual;
  bool found = false;
  if (am.name == "id" && !el.id.empty()) {
    actual = el.id;
    found = true;
  } else if (am.name == "class" && !el.classes.empty()) {
    for (size_t i = 0; i < el.classes.size(); ++i) {
      if (i > 0) actual.push_back(' ');
      actual.append(el.classes[i]);
    }
    found = true;
  } else {
    auto it = el.attributes.find(am.name);
    if (it != el.attributes.end()) {
      actual = it->second;
      found = true;
    }
  }
  if (!found) return false;
  if (am.op == AttributeMatcher::Op::Exists) return true;

  std::string a = am.caseInsensitive ? toLower(actual) : actual;
  std::string b = am.caseInsensitive ? toLower(am.value) : am.value;

  switch (am.op) {
    case AttributeMatcher::Op::Equals:
      return a == b;
    case AttributeMatcher::Op::Includes: {
      if (b.empty()) return false;
      for (const auto& w : splitWords(a)) {
        if (w == b) return true;
      }
      return false;
    }
    case AttributeMatcher::Op::DashMatch:
      return a == b || (a.size() > b.size() && a.compare(0, b.size(), b) == 0 && a[b.size()] == '-');
    case AttributeMatcher::Op::Prefix:
      return !b.empty() && a.size() >= b.size() && a.compare(0, b.size(), b) == 0;
    case AttributeMatcher::Op::Suffix:
      return !b.empty() && a.size() >= b.size() && a.compare(a.size() - b.size(), b.size(), b) == 0;
    case AttributeMatcher::Op::Substring:
      return !b.empty() && a.find(b) != std::string::npos;
    case AttributeMatcher::Op::Exists:
      return true;
  }
  return false;
}

inline bool matchesChain(const ElementInfo& target, const std::vector<SelectorPart>& chain);

inline bool matchesPart(const ElementInfo& el, const SelectorPart& part) {
  if ((el.state & part.requiredState) != part.requiredState) return false;
  if (!part.id.empty() && el.id != part.id) return false;
  if (!part.tag.empty() && toLower(el.tag) != part.tag) return false;
  for (const auto& cls : part.classes) {
    if (std::find(el.classes.begin(), el.classes.end(), cls) == el.classes.end()) return false;
  }
  for (const auto& am : part.attributes) {
    if (!matchesAttribute(el, am)) return false;
  }
  if (part.firstChild) {
    if (el.prevSibling != nullptr || (el.siblingIndex > 1)) return false;
  }
  if (part.lastChild) {
    if (el.hasNextSibling) return false;
    if (el.siblingCount > 0 && computeSiblingIndex1Based(el) != el.siblingCount) return false;
  }
  if (part.onlyChild) {
    if (el.prevSibling != nullptr || el.hasNextSibling) return false;
    if (el.siblingIndex > 1) return false;
    if (el.siblingCount > 1) return false;
  }
  if (part.isEnabled && (el.state & StateDisabled)) return false;
  if (part.isEmpty && !el.isEmpty) return false;
  if (part.isRoot && el.parent != nullptr) return false;
  if (part.isLink && el.attributes.find("href") == el.attributes.end()) return false;
  for (const auto& cp : part.customPseudos) {
    auto it1 = el.attributes.find("__pseudo:" + cp);
    auto it2 = el.attributes.find(cp);
    bool truthy = (it1 != el.attributes.end() && it1->second != "false" && it1->second != "0") ||
                  (it2 != el.attributes.end() && it2->second != "false" && it2->second != "0");
    if (!truthy) return false;
  }
  if (!part.nthChild.empty()) {
    int idx = computeSiblingIndex1Based(el);
    for (const auto& nf : part.nthChild) {
      if (!nf.matches(idx)) return false;
    }
  }
  if (!part.nthLastChild.empty()) {
    if (el.siblingCount <= 0) return false;
    int idx = el.siblingCount - computeSiblingIndex1Based(el) + 1;
    for (const auto& nf : part.nthLastChild) {
      if (!nf.matches(idx)) return false;
    }
  }
  if (part.firstOfType || part.lastOfType || part.onlyOfType ||
      !part.nthOfType.empty() || !part.nthLastOfType.empty()) {
    std::string tagLower = toLower(el.tag);
    int prevSame = 0;
    for (const ElementInfo* p = el.prevSibling; p != nullptr; p = p->prevSibling) {
      if (toLower(p->tag) == tagLower) ++prevSame;
    }
    int ofTypeIdx = prevSame + 1;
    bool knowRow = el.siblingsOfType >= 1;
    int ofTypeCount = knowRow ? el.siblingsOfType : -1;
    int ofLastIdx = knowRow ? ofTypeCount - ofTypeIdx + 1 : (el.hasNextSibling ? -1 : 1);
    if (part.firstOfType && ofTypeIdx != 1) return false;
    if (part.lastOfType) {
      if (knowRow) {
        if (ofTypeIdx != ofTypeCount) return false;
      } else if (el.hasNextSibling) {
        return false;
      }
    }
    if (part.onlyOfType) {
      if (knowRow) {
        if (ofTypeCount != 1) return false;
      } else if (ofTypeIdx != 1 || el.hasNextSibling) {
        return false;
      }
    }
    for (const auto& nf : part.nthOfType) {
      if (!nf.matches(ofTypeIdx)) return false;
    }
    for (const auto& nf : part.nthLastOfType) {
      if (ofLastIdx < 0 || !nf.matches(ofLastIdx)) return false;
    }
  }
  for (const auto& fp : part.functionals) {
    bool anyMatch = false;
    for (const auto& branch : fp.branches) {
      if (matchesChain(el, branch)) { anyMatch = true; break; }
    }
    if (fp.kind == FunctionalPseudo::Kind::Not) {
      if (anyMatch) return false;
    } else {
      if (!anyMatch) return false;
    }
  }
  return true;
}

inline bool matchesChain(const ElementInfo& target, const std::vector<SelectorPart>& chain) {
  if (chain.empty()) return false;
  int idx = static_cast<int>(chain.size()) - 1;
  if (!matchesPart(target, chain[idx])) return false;

  const ElementInfo* cur = &target;
  while (idx > 0) {
    Combinator comb = chain[idx].combinator;
    --idx;
    const SelectorPart& req = chain[idx];

    if (comb == Combinator::Child) {
      cur = cur->parent;
      if (!cur || !matchesPart(*cur, req)) return false;
    } else if (comb == Combinator::Descendant) {
      cur = cur->parent;
      bool matched = false;
      while (cur) {
        if (matchesPart(*cur, req)) { matched = true; break; }
        cur = cur->parent;
      }
      if (!matched) return false;
    } else if (comb == Combinator::Adjacent) {
      cur = cur->prevSibling;
      if (!cur || !matchesPart(*cur, req)) return false;
    } else if (comb == Combinator::Sibling) {
      cur = cur->prevSibling;
      bool matched = false;
      while (cur) {
        if (matchesPart(*cur, req)) { matched = true; break; }
        cur = cur->prevSibling;
      }
      if (!matched) return false;
    } else {
      return false;
    }
  }
  return true;
}

inline std::string defaultStylesCss() {
  return R"(
    .rcx-h1 { font-size: 32px; font-weight: 700; }
    .rcx-h2 { font-size: 24px; font-weight: 700; }
    .rcx-h3 { font-size: 18.72px; font-weight: 700; }
    .rcx-h4 { font-size: 16px; font-weight: 700; }
    .rcx-h5 { font-size: 13.28px; font-weight: 700; }
    .rcx-h6 { font-size: 10.72px; font-weight: 700; }
    .rcx-link { color: #2563ebff; }
    .rcx-button { padding: 10px 16px; border-radius: 8px; background-color: #2563ebff; display: flex; flex-direction: column; align-items: center; }
    .rcx-button-disabled { opacity: 0.5; }
    .rcx-button-text { color: #ffffffff; font-weight: 600; }
  )";
}

inline Declaration parseDeclaration(const std::string& prop, std::string val) {
  Declaration d;
  d.property = prop;
  val = trim(val);

  size_t bang = val.rfind('!');
  if (bang != std::string::npos) {
    std::string after = toLower(trim(val.substr(bang + 1)));
    if (after == "important") {
      d.important = true;
      val = trim(val.substr(0, bang));
    }
  }
  d.value = val;
  return d;
}

inline bool isRootSelector(const std::string& selector) {
  std::string s = toLower(trim(selector));
  return s == ":root" || s == "html";
}

inline bool evalSupportsCondition(const std::string& raw) {
  std::string h = trim(raw);
  std::string lh = toLower(h);
  if (lh.rfind("not ", 0) == 0) {
    return !evalSupportsCondition(h.substr(4));
  }
  auto splitTopOp = [&](const std::string& op) -> std::vector<std::string> {
    std::vector<std::string> parts;
    int depth = 0;
    size_t start = 0;
    for (size_t i = 0; i < h.size(); ++i) {
      if (h[i] == '(') ++depth;
      else if (h[i] == ')' && depth > 0) --depth;
      else if (depth == 0 && i + op.size() <= h.size() && toLower(h.substr(i, op.size())) == op) {
        parts.push_back(trim(h.substr(start, i - start)));
        start = i + op.size();
        i += op.size() - 1;
      }
    }
    if (start > 0) parts.push_back(trim(h.substr(start)));
    return parts;
  };
  auto orParts = splitTopOp(" or ");
  if (orParts.size() > 1) {
    for (const auto& p : orParts) if (evalSupportsCondition(p)) return true;
    return false;
  }
  auto andParts = splitTopOp(" and ");
  if (andParts.size() > 1) {
    for (const auto& p : andParts) if (!evalSupportsCondition(p)) return false;
    return true;
  }
  if (!h.empty() && h.front() == '(' && h.back() == ')') {
    std::string inner = trim(h.substr(1, h.size() - 2));
    if (toLower(inner).rfind("selector(", 0) == 0 && inner.back() == ')') {
      std::string sel = inner.substr(9, inner.size() - 10);
      PseudoElement pe = PseudoElement::None;
      extractPseudoElement(sel, pe);
      std::vector<SelectorPart> ch;
      Specificity sp;
      return parseSelectorChain(sel, ch, sp);
    }
    size_t colon = inner.find(':');
    if (colon != std::string::npos) {
      std::string prop = toLower(trim(inner.substr(0, colon)));
      std::string val = trim(inner.substr(colon + 1));
      if (prop.empty() || val.empty()) return false;
      if (val.find("unknown") != std::string::npos) return false;
      int pbal = 0;
      for (char c : val) {
        if (c == '(') ++pbal;
        else if (c == ')') { --pbal; if (pbal < 0) return false; }
      }
      if (pbal != 0) return false;
      if (!std::isalpha(static_cast<unsigned char>(prop[0])) && prop[0] != '-') return false;
      for (char c : prop) {
        if (!isIdentChar(c)) return false;
      }
      int bbal = 0;
      for (char c : val) {
        if (c == '[') ++bbal;
        else if (c == ']') { --bbal; if (bbal < 0) return false; }
      }
      return bbal == 0;
    }
    return evalSupportsCondition(inner);
  }
  return false;
}

inline void parseKeyframesBlock(const std::string& name, const std::string& body, Stylesheet& sheet) {
  KeyframesRule kf;
  kf.name = trim(name);
  size_t i = 0;
  while (i < body.size()) {
    size_t open = body.find('{', i);
    if (open == std::string::npos) break;
    size_t close = findMatchingBrace(body, open);
    if (close == std::string::npos) break;
    std::string sel = trim(body.substr(i, open - i));
    std::string stopBody = body.substr(open + 1, close - open - 1);
    i = close + 1;

    std::vector<Declaration> decls;
    for (const auto& item : splitDelim(stopBody, ';')) {
      size_t colon = item.find(':');
      if (colon == std::string::npos) continue;
      std::string prop = toLower(trim(item.substr(0, colon)));
      std::string val = trim(item.substr(colon + 1));
      if (!prop.empty()) decls.push_back(parseDeclaration(prop, val));
    }

    for (const auto& tokRaw : splitDelim(sel, ',')) {
      std::string tok = toLower(trim(tokRaw));
      float offset = 0.0f;
      if (tok == "from") offset = 0.0f;
      else if (tok == "to") offset = 1.0f;
      else if (!tok.empty() && tok.back() == '%') {
        offset = std::strtof(tok.c_str(), nullptr) / 100.0f;
      } else {
        continue;
      }
      offset = std::max(0.0f, std::min(1.0f, offset));
      kf.stops.push_back({offset, decls});
    }
  }
  std::sort(kf.stops.begin(), kf.stops.end(), [](const KeyframeStop& a, const KeyframeStop& b) {
    return a.offset < b.offset;
  });
  if (!kf.name.empty()) sheet.keyframes[kf.name] = std::move(kf);
}

inline void parseFontFaceBlock(const std::string& body, Stylesheet& sheet) {
  FontFaceRule ff;
  for (const auto& item : splitDelim(body, ';')) {
    size_t colon = item.find(':');
    if (colon == std::string::npos) continue;
    std::string prop = toLower(trim(item.substr(0, colon)));
    std::string val = trim(item.substr(colon + 1));
    if (prop.empty()) continue;
    if (prop == "font-family") ff.fontFamily = val;
    else if (prop == "src") ff.src = val;
    else if (prop == "font-weight") ff.fontWeight = val;
    else if (prop == "font-style") ff.fontStyle = val;
    ff.declarations.push_back(parseDeclaration(prop, val));
  }
  if (!ff.fontFamily.empty() || !ff.declarations.empty()) {
    sheet.fontFaces.push_back(std::move(ff));
  }
}

inline ContainerQuery parseContainerQuery(const std::string& header, float rootFontSize) {
  ContainerQuery cq;
  std::string h = trim(header);
  if (toLower(h).rfind("@container", 0) == 0) h = trim(h.substr(10));

  size_t firstCond = h.find('(');
  size_t stylePos = toLower(h).find("style(");
  if (stylePos != std::string::npos && (firstCond == std::string::npos || stylePos < firstCond)) {
    firstCond = stylePos;
  }
  std::string condPart;
  if (firstCond != std::string::npos) {
    cq.name = trim(h.substr(0, firstCond));
    condPart = h.substr(firstCond);
  } else {
    cq.name = h;
  }

  std::string remaining;
  size_t i = 0;
  while (i < condPart.size()) {
    if (i + 6 <= condPart.size() && toLower(condPart.substr(i, 6)) == "style(") {
      size_t open = i + 5;
      size_t close = findMatchingParen(condPart, open);
      if (close != std::string::npos) {
        std::string inner = condPart.substr(open + 1, close - open - 1);
        size_t colon = inner.find(':');
        if (colon != std::string::npos) {
          cq.styleConditions.push_back({trim(inner.substr(0, colon)), trim(inner.substr(colon + 1))});
        }
        i = close + 1;
        continue;
      }
    }
    remaining.push_back(condPart[i++]);
  }
  cq.condition = parseMediaQuery(remaining, rootFontSize);
  return cq;
}

inline bool containerGroupsMatch(
    const std::vector<ContainerQuery>& groups,
    const ElementInfo& el,
    const std::unordered_map<std::string, std::string>* liveVars = nullptr) {
  for (const auto& g : groups) {
    bool matched = false;
    for (const ElementInfo* cur = el.parent; cur != nullptr; cur = cur->parent) {
      if (!g.name.empty() && cur->containerName != g.name) continue;
      bool sizeOk = true;
      if (!g.condition.empty()) {
        if (cur->containerWidth < 0.0f && cur->containerHeight < 0.0f) continue;
        Viewport cvp{cur->containerWidth >= 0.0f ? cur->containerWidth : 0.0f,
                     cur->containerHeight >= 0.0f ? cur->containerHeight : 0.0f,
                     false};
        sizeOk = g.condition.matches(cvp);
      }
      if (!sizeOk) continue;
      bool styleOk = true;
      for (const auto& sc : g.styleConditions) {
        bool matchedProp = false;
        if (liveVars) {
          auto vit = liveVars->find(sc.property);
          if (vit != liveVars->end() && trim(vit->second) == sc.value) matchedProp = true;
        }
        if (!matchedProp) {
          auto it = cur->attributes.find(sc.property);
          if (it != cur->attributes.end() && trim(it->second) == sc.value) matchedProp = true;
        }
        if (!matchedProp) { styleOk = false; break; }
      }
      if (styleOk) { matched = true; break; }
    }
    if (!matched) return false;
  }
  return true;
}

inline void parseBlock(
    const std::string& css,
    const std::vector<MediaQuery>& activeMedia,
    const std::vector<ContainerQuery>& activeContainers,
    int activeLayer,
    Stylesheet& sheet) {
  size_t i = 0;
  while (i < css.size()) {
    while (i < css.size() && std::isspace(static_cast<unsigned char>(css[i]))) ++i;
    if (i >= css.size()) break;
    if (css[i] == '@') {
      size_t semi = css.find(';', i);
      size_t brace = css.find('{', i);
      if (semi != std::string::npos && (brace == std::string::npos || semi < brace)) {
        std::string stmt = trim(css.substr(i, semi - i));
        i = semi + 1;
        if (toLower(stmt).rfind("@layer", 0) == 0) {
          for (const auto& nm : splitDelim(stmt.substr(6), ',')) {
            sheet.ensureLayer(trim(nm));
          }
        }
        continue;
      }
    }

    size_t open = css.find('{', i);
    if (open == std::string::npos) break;
    size_t close = findMatchingBrace(css, open);
    if (close == std::string::npos) break;

    std::string selectorList = trim(css.substr(i, open - i));
    std::string body = css.substr(open + 1, close - open - 1);
    i = close + 1;

    if (selectorList.empty()) continue;
    std::string lowHeader = toLower(selectorList);

    if (lowHeader.rfind("@media", 0) == 0) {
      MediaQuery mq = parseMediaQuery(selectorList, sheet.rootFontSize);
      std::vector<MediaQuery> nextMedia = activeMedia;
      if (!mq.empty()) nextMedia.push_back(std::move(mq));
      parseBlock(body, nextMedia, activeContainers, activeLayer, sheet);
      continue;
    }
    if (lowHeader.rfind("@container", 0) == 0) {
      ContainerQuery cq = parseContainerQuery(selectorList, sheet.rootFontSize);
      std::vector<ContainerQuery> nextContainers = activeContainers;
      nextContainers.push_back(std::move(cq));
      parseBlock(body, activeMedia, nextContainers, activeLayer, sheet);
      continue;
    }
    if (lowHeader.rfind("@supports", 0) == 0) {
      if (evalSupportsCondition(selectorList.substr(9))) {
        parseBlock(body, activeMedia, activeContainers, activeLayer, sheet);
      }
      continue;
    }
    if (lowHeader.rfind("@layer", 0) == 0) {
      std::string layerName = trim(selectorList.substr(6));
      int layerIdx = -1;
      if (layerName.empty()) {
        layerIdx = sheet.ensureLayer("__anon_" + std::to_string(sheet.anonLayerCounter++));
      } else {
        std::string fullName = layerName;
        if (activeLayer >= 0 && activeLayer < static_cast<int>(sheet.layerOrder.size())) {
          fullName = sheet.layerOrder[activeLayer] + "." + layerName;
        }
        layerIdx = sheet.ensureLayer(fullName);
      }
      parseBlock(body, activeMedia, activeContainers, layerIdx, sheet);
      continue;
    }
    if (lowHeader.rfind("@keyframes", 0) == 0) {
      parseKeyframesBlock(selectorList.substr(10), body, sheet);
      continue;
    }
    if (lowHeader.rfind("@font-face", 0) == 0) {
      parseFontFaceBlock(body, sheet);
      continue;
    }
    if (selectorList[0] == '@') continue;

    std::vector<std::string> selectors = splitDelim(selectorList, ',');
    bool hasRoot = false;
    std::vector<std::string> nonRootSelectors;
    for (const auto& sel : selectors) {
      if (isRootSelector(sel)) hasRoot = true;
      else nonRootSelectors.push_back(sel);
    }

    if (hasRoot) {
      if (activeMedia.empty()) {
        for (const auto& item : splitDelim(body, ';')) {
          size_t colon = item.find(':');
          if (colon == std::string::npos) continue;
          std::string prop = trim(item.substr(0, colon));
          std::string val = trim(item.substr(colon + 1));
          if (prop.rfind("--", 0) == 0) {
            Declaration d = parseDeclaration(prop, val);
            auto it = sheet.variables.find(prop);
            if (it == sheet.variables.end() || d.important || !it->second.important) {
              sheet.variables[prop] = std::move(d);
            }
          } else if (toLower(prop) == "font-size") {
            Declaration d = parseDeclaration(toLower(prop), val);
            CssValue parsed = parseValue("font-size", d.value, sheet.rootFontSize, sheet.rootFontSize, 1.0f);
            if (parsed.kind == CssValue::Kind::Number) sheet.rootFontSize = parsed.number;
          }
        }
      } else {
        MediaRootVariables mrv;
        mrv.mediaGroups = activeMedia;
        mrv.order = sheet.nextRuleOrder++;
        for (const auto& item : splitDelim(body, ';')) {
          size_t colon = item.find(':');
          if (colon == std::string::npos) continue;
          std::string prop = trim(item.substr(0, colon));
          std::string val = trim(item.substr(colon + 1));
          if (prop.rfind("--", 0) == 0) {
            mrv.declarations.push_back(parseDeclaration(prop, val));
          } else if (toLower(prop) == "font-size") {
            Declaration d = parseDeclaration(toLower(prop), val);
            mrv.hasRootFontSize = true;
            mrv.rootFontSizeValue = d.value;
          }
        }
        if (!mrv.declarations.empty() || mrv.hasRootFontSize) {
          sheet.mediaVariables.push_back(std::move(mrv));
        }
      }
    }

    for (const std::string& selector : nonRootSelectors) {
      std::string selCopy = selector;
      PseudoElement pe = PseudoElement::None;
      uint8_t peState = StateNone;
      std::string peName;
      extractPseudoElement(selCopy, pe, &peState, &peName);
      std::vector<SelectorPart> chain;
      Specificity spec;
      if (!parseSelectorChain(trim(selCopy), chain, spec)) {
        sheet.warnings.push_back("Skipped unsupported selector: " + trim(selector));
        continue;
      }
      if (pe != PseudoElement::None) {
        spec.types += 1;
        if (peState != StateNone && !chain.empty()) {
          chain.back().requiredState |= peState;
          spec.classes += 1;
        }
      }

      Rule rule;
      rule.chain = std::move(chain);
      rule.pseudo = pe;
      rule.pseudoName = std::move(peName);
      rule.mediaGroups = activeMedia;
      rule.containerGroups = activeContainers;
      rule.layerIndex = activeLayer;
      rule.specificity = spec;
      rule.order = sheet.nextRuleOrder++;

      std::string declOnly;
      std::string nestedCss;
      size_t bi = 0;
      while (bi < body.size()) {
        size_t nbOpen = body.find('{', bi);
        if (nbOpen == std::string::npos) {
          declOnly.append(body.substr(bi));
          break;
        }
        size_t nbClose = findMatchingBrace(body, nbOpen);
        if (nbClose == std::string::npos) break;
        size_t lastSemi = body.rfind(';', nbOpen);
        size_t selStart = (lastSemi == std::string::npos || lastSemi < bi) ? bi : lastSemi + 1;
        if (selStart > bi) declOnly.append(body.substr(bi, selStart - bi));

        std::string nSel = trim(body.substr(selStart, nbOpen - selStart));
        std::string nBody = body.substr(nbOpen + 1, nbClose - nbOpen - 1);
        bi = nbClose + 1;

        std::string parentSel = trim(selector);
        for (const auto& nsPartRaw : splitDelim(nSel, ',')) {
          std::string nsPart = trim(nsPartRaw);
          if (nsPart.empty()) continue;
          std::string combined;
          if (nsPart.find('&') != std::string::npos) {
            for (char c : nsPart) {
              if (c == '&') combined.append(parentSel);
              else combined.push_back(c);
            }
          } else {
            combined = parentSel + " " + nsPart;
          }
          nestedCss.append(combined + " { " + nBody + " }\n");
        }
      }

      for (const auto& item : splitDelim(declOnly, ';')) {
        size_t colon = item.find(':');
        if (colon == std::string::npos) continue;
        std::string prop = toLower(trim(item.substr(0, colon)));
        std::string val = trim(item.substr(colon + 1));
        if (prop.empty()) continue;
        Declaration decl = parseDeclaration(prop, val);
        if (prop.rfind("--", 0) == 0) {
          rule.variables.push_back(std::move(decl));
        } else {
          rule.declarations.push_back(std::move(decl));
        }
      }
      if (!rule.declarations.empty() || !rule.variables.empty()) {
        sheet.rules.push_back(std::move(rule));
      }
      if (!nestedCss.empty()) {
        parseBlock(nestedCss, activeMedia, activeContainers, activeLayer, sheet);
      }
    }
  }
}

inline void appendStylesheet(Stylesheet& sheet, const std::string& rawCss) {
  parseBlock(stripComments(rawCss), {}, {}, -1, sheet);
  sheet.buildIndex();
}

inline Stylesheet parseStylesheet(
    const std::string& rawCss,
    bool includeDefaults = true,
    float fontScale = 1.0f) {
  Stylesheet sheet;
  sheet.fontScale = fontScale;
  std::string combined = includeDefaults ? (defaultStylesCss() + "\n" + rawCss) : rawCss;
  parseBlock(stripComments(combined), {}, {}, -1, sheet);
  sheet.buildIndex();
  return sheet;
}

inline void appendElementKey(std::string& key, const ElementInfo& el) {
  auto appendField = [&](const std::string& s) {
    key.append(std::to_string(s.size()));
    key.push_back(':');
    key.append(s);
    key.push_back('\x1f');
  };
  appendField(el.tag);
  appendField(el.id);
  key.append(std::to_string(el.classes.size()));
  key.push_back(':');
  for (const auto& c : el.classes) appendField(c);
  key.append(std::to_string(el.attributes.size()));
  key.push_back(':');
  if (!el.attributes.empty()) {
    std::vector<std::string> keys;
    keys.reserve(el.attributes.size());
    for (const auto& [k, _] : el.attributes) keys.push_back(k);
    std::sort(keys.begin(), keys.end());
    for (const auto& k : keys) {
      appendField(k);
      appendField(el.attributes.at(k));
    }
  }
  key.append(std::to_string(el.state));
  key.push_back(el.hasNextSibling ? '1' : '0');
  key.push_back(el.isEmpty ? '1' : '0');
  key.append(std::to_string(el.siblingIndex));
  key.push_back(',');
  key.append(std::to_string(el.siblingCount));
  key.push_back(',');
  key.append(std::to_string(el.siblingsOfType));
  key.push_back('@');
  key.append(std::to_string(static_cast<int>(el.containerWidth)));
  key.push_back('x');
  key.append(std::to_string(static_cast<int>(el.containerHeight)));
  appendField(el.containerName);
  key.push_back('\x1e');
}

inline std::string makeCacheKey(const ElementInfo& el) {
  std::string key;
  for (const ElementInfo* cur = &el; cur != nullptr; cur = cur->parent) {
    appendElementKey(key, *cur);
    for (const ElementInfo* sib = cur->prevSibling; sib != nullptr; sib = sib->prevSibling) {
      key.push_back('~');
      appendElementKey(key, *sib);
    }
    key.push_back('\x1d');
  }
  return key;
}

inline int layerRank(int layerIndex, bool important, size_t totalLayers) {
  if (!important) return (layerIndex < 0) ? static_cast<int>(totalLayers) : layerIndex;
  return (layerIndex < 0) ? -1 : static_cast<int>(totalLayers) - 1 - layerIndex;
}

inline std::vector<const Rule*> collectMatchedRules(
    const Stylesheet& sheet,
    const ElementInfo& element,
    const Viewport& vp,
    PseudoElement pseudo = PseudoElement::None,
    const std::unordered_map<std::string, std::string>* liveVars = nullptr,
    const std::string& pseudoName = {}) {
  std::vector<size_t> candidates;
  auto addBucket = [&](const std::vector<size_t>& bucket) {
    candidates.insert(candidates.end(), bucket.begin(), bucket.end());
  };

  if (!element.id.empty()) {
    auto it = sheet.rulesById.find(element.id);
    if (it != sheet.rulesById.end()) addBucket(it->second);
  }
  for (const auto& cls : element.classes) {
    auto it = sheet.rulesByClass.find(cls);
    if (it != sheet.rulesByClass.end()) addBucket(it->second);
  }
  if (!element.tag.empty()) {
    auto it = sheet.rulesByTag.find(toLower(element.tag));
    if (it != sheet.rulesByTag.end()) addBucket(it->second);
  }
  addBucket(sheet.universalRules);

  std::sort(candidates.begin(), candidates.end());
  candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());

  std::vector<const Rule*> matched;
  std::string wantName = toLower(trim(pseudoName));
  while (!wantName.empty() && wantName.front() == ':') wantName.erase(wantName.begin());
  for (size_t idx : candidates) {
    const Rule& rule = sheet.rules[idx];
    if (rule.pseudo == pseudo &&
        (pseudo != PseudoElement::Other || wantName.empty() || rule.pseudoName == wantName) &&
        mediaGroupsMatch(rule.mediaGroups, vp) &&
        containerGroupsMatch(rule.containerGroups, element, liveVars) &&
        matchesChain(element, rule.chain)) {
      matched.push_back(&rule);
    }
  }

  std::sort(matched.begin(), matched.end(), [](const Rule* a, const Rule* b) {
    if (a->specificity < b->specificity) return true;
    if (b->specificity < a->specificity) return false;
    return a->order < b->order;
  });
  return matched;
}

inline std::unordered_map<std::string, CssValue> resolve(
    const Stylesheet& sheet,
    const ElementInfo& element,
    const Viewport& vp = {},
    PseudoElement pseudo = PseudoElement::None,
    const std::string& pseudoName = {}) {
  std::string cacheKey = makeCacheKey(element);
  if (pseudo != PseudoElement::None) {
    cacheKey.push_back(pseudo == PseudoElement::Before ? 'B' : pseudo == PseudoElement::After ? 'A' : 'O');
    if (pseudo == PseudoElement::Other && !pseudoName.empty()) {
      for (char c : toLower(trim(pseudoName))) {
        if (c == ':') continue;
        cacheKey.push_back(c);
      }
    }
  }
  {
    std::lock_guard<std::mutex> lock(*sheet.cacheMutex);
    if (!sheet.cacheValid || !(sheet.cachedViewport == vp)) {
      sheet.invalidateCacheUnlocked();
      sheet.cachedViewport = vp;
      sheet.cacheValid = true;
    }
  }
  std::unordered_map<std::string, CssValue> cachedResult;
  if (sheet.cacheTryGet(cacheKey, cachedResult)) return cachedResult;

  std::vector<const ElementInfo*> lineage;
  for (const ElementInfo* cur = &element; cur != nullptr; cur = cur->parent) {
    lineage.push_back(cur);
  }
  std::reverse(lineage.begin(), lineage.end());

  float effectiveRootFontSize = sheet.rootFontSize;
  for (const auto& mrv : sheet.mediaVariables) {
    if (mrv.hasRootFontSize && mediaGroupsMatch(mrv.mediaGroups, vp)) {
      CssValue parsed = parseValue("font-size", mrv.rootFontSizeValue, effectiveRootFontSize, effectiveRootFontSize, 1.0f, vp);
      if (parsed.kind == CssValue::Kind::Number) effectiveRootFontSize = parsed.number;
    }
  }

  struct PrioritizedVar {
    bool important = false;
    int layer = -1;
    Specificity spec;
    size_t order = 0;
    std::string value;
  };
  std::unordered_map<std::string, PrioritizedVar> rootVarMap;
  for (const auto& [k, d] : sheet.variables) {
    rootVarMap[k] = {d.important, -1, {}, 0, d.value};
  }
  for (const auto& mrv : sheet.mediaVariables) {
    if (!mediaGroupsMatch(mrv.mediaGroups, vp)) continue;
    for (const auto& d : mrv.declarations) {
      auto it = rootVarMap.find(d.property);
      bool replace = (it == rootVarMap.end()) ||
                     (d.important && !it->second.important) ||
                     (d.important == it->second.important && mrv.order >= it->second.order);
      if (replace) rootVarMap[d.property] = {d.important, -1, {}, mrv.order, d.value};
    }
  }

  std::unordered_map<std::string, std::string> inheritedVars;
  inheritedVars.reserve(rootVarMap.size());
  for (const auto& [k, pv] : rootVarMap) inheritedVars[k] = pv.value;

  std::unordered_map<std::string, CssValue> inheritedProps;
  float parentFontSize = effectiveRootFontSize;
  std::unordered_map<std::string, CssValue> result;

  for (size_t depth = 0; depth < lineage.size(); ++depth) {
    const ElementInfo& nodeEl = *lineage[depth];
    bool isTarget = (depth + 1 == lineage.size());
    auto matched = collectMatchedRules(sheet, nodeEl, vp, isTarget ? pseudo : PseudoElement::None,
                                       &inheritedVars, isTarget ? pseudoName : std::string());

    const size_t totalLayers = sheet.layerOrder.size();
    std::unordered_map<std::string, PrioritizedVar> localVarMap;
    for (const Rule* rule : matched) {
      for (const auto& d : rule->variables) {
        auto it = localVarMap.find(d.property);
        int curRank = layerRank(rule->layerIndex, d.important, totalLayers);
        int prevRank = (it == localVarMap.end()) ? -999999 : layerRank(it->second.layer, it->second.important, totalLayers);
        bool replace = (it == localVarMap.end()) ||
                       (d.important && !it->second.important) ||
                       (d.important == it->second.important &&
                        (curRank > prevRank ||
                         (curRank == prevRank &&
                          ((it->second.spec < rule->specificity) ||
                           (!(rule->specificity < it->second.spec) && rule->order >= it->second.order)))));
        if (replace) localVarMap[d.property] = {d.important, rule->layerIndex, rule->specificity, rule->order, d.value};
      }
    }
    for (const auto& [k, pv] : localVarMap) {
      inheritedVars[k] = pv.value;
    }

    struct FlatDecl {
      bool important = false;
      int layer = -1;
      Specificity spec;
      size_t order = 0;
      size_t declIdx = 0;
      std::string property;
      std::string value;
    };
    std::vector<FlatDecl> flat;
    size_t declCounter = 0;
    for (const Rule* rule : matched) {
      for (const auto& d : rule->declarations) {
        if (!isTarget && !isInheritableProperty(d.property)) continue;
        flat.push_back({d.important, rule->layerIndex, rule->specificity, rule->order, declCounter++, d.property, d.value});
      }
    }
    std::stable_sort(flat.begin(), flat.end(), [totalLayers](const FlatDecl& a, const FlatDecl& b) {
      if (a.important != b.important) return !a.important && b.important;
      int la = layerRank(a.layer, a.important, totalLayers);
      int lb = layerRank(b.layer, b.important, totalLayers);
      if (la != lb) return la < lb;
      if (a.spec < b.spec) return true;
      if (b.spec < a.spec) return false;
      if (a.order != b.order) return a.order < b.order;
      return a.declIdx < b.declIdx;
    });

    float elementFontSize = parentFontSize;
    bool hasOwnFontSize = false;
    bool ownFontSizeImportant = false;
    for (const auto& d : flat) {
      if (d.property == "font-size") {
        std::string expanded = resolveVariables(d.value, inheritedVars);
        std::string lv = toLower(trim(expanded));
        if (lv == "inherit" || lv == "unset") {
          elementFontSize = parentFontSize;
          hasOwnFontSize = true;
          ownFontSizeImportant = d.important;
        } else if (lv == "initial") {
          elementFontSize = effectiveRootFontSize;
          hasOwnFontSize = true;
          ownFontSizeImportant = d.important;
        } else {
          CssValue parsed = parseValue("font-size", expanded, parentFontSize, effectiveRootFontSize, sheet.fontScale, vp, parentFontSize);
          if (parsed.kind == CssValue::Kind::Number) {
            elementFontSize = parsed.number;
            hasOwnFontSize = true;
            ownFontSizeImportant = d.important;
          }
        }
      }
    }

    std::unordered_map<std::string, CssValue> current = inheritedProps;
    if (isTarget) result = current;

    for (const auto& d : flat) {
      std::string expandedVal = resolveVariables(d.value, inheritedVars);
      for (const auto& [expProp, expVal] : expandShorthand(d.property, expandedVal)) {
        std::string camel = toCamelCase(expProp);
        std::string lv = toLower(trim(expVal));

        if (lv == "inherit" || (lv == "unset" && isInheritableProperty(expProp))) {
          auto pit = inheritedProps.find(camel);
          if (pit != inheritedProps.end()) {
            CssValue v = pit->second;
            v.important = d.important;
            if (isTarget) result[camel] = v;
            if (isInheritableProperty(expProp)) current[camel] = v;
          }
          continue;
        }
        if (lv == "initial" || (lv == "unset" && !isInheritableProperty(expProp))) {
          if (isTarget) result.erase(camel);
          if (isInheritableProperty(expProp)) current.erase(camel);
          continue;
        }
        if (lv == "revert" || lv == "revert-layer") {
          auto pit = inheritedProps.find(camel);
          if (isInheritableProperty(expProp) && pit != inheritedProps.end()) {
            CssValue v = pit->second;
            v.important = d.important;
            if (isTarget) result[camel] = v;
            current[camel] = v;
          } else {
            if (isTarget) result.erase(camel);
            if (isInheritableProperty(expProp)) current.erase(camel);
          }
          continue;
        }

        std::string finalVal = expVal;
        size_t searchPos = 0;
        while (true) {
          std::string lf = toLower(finalVal);
          size_t ap = lf.find("attr(", searchPos);
          if (ap == std::string::npos) break;
          size_t close = findMatchingParen(finalVal, ap + 4);
          if (close == std::string::npos) break;
          std::string inner = finalVal.substr(ap + 5, close - ap - 5);
          size_t comma = inner.find(',');
          std::string attrName = toLower(trim(comma == std::string::npos ? inner : inner.substr(0, comma)));
          std::string fallback = comma == std::string::npos ? "" : trim(inner.substr(comma + 1));
          auto ait = nodeEl.attributes.find(attrName);
          std::string replacement = (ait != nodeEl.attributes.end()) ? ait->second : fallback;
          finalVal = finalVal.substr(0, ap) + replacement + finalVal.substr(close + 1);
          searchPos = ap + replacement.size();
        }
        float parentLen = -1.0f;
        if (nodeEl.parent) {
          bool isVert = (expProp == "height" || expProp == "min-height" || expProp == "max-height" ||
                         expProp == "top" || expProp == "bottom");
          parentLen = isVert ? nodeEl.parent->containerHeight : nodeEl.parent->containerWidth;
        }
        if (expProp == "font-size") parentLen = parentFontSize;
        float refFont = (expProp == "font-size") ? parentFontSize : elementFontSize;
        CssValue parsed = parseValue(expProp, finalVal, refFont, effectiveRootFontSize, sheet.fontScale, vp, parentLen);
        if (parsed.kind == CssValue::Kind::Unsupported) continue;
        parsed.important = d.important;

        if (isTarget) result[camel] = parsed;
        if (isInheritableProperty(expProp)) current[camel] = parsed;
      }
    }

    if (hasOwnFontSize && isTarget) {
      auto it = result.find("fontSize");
      if (it != result.end()) it->second.important = ownFontSizeImportant;
    }

    inheritedProps = std::move(current);
    parentFontSize = elementFontSize;
  }

  sheet.cachePut(cacheKey, result);
  return result;
}

inline std::unordered_map<std::string, CssValue> resolve(
    const Stylesheet& sheet,
    const std::vector<std::string>& classNames,
    const Viewport& vp = {}) {
  ElementInfo el;
  el.classes = classNames;
  return resolve(sheet, el, vp);
}

inline std::unordered_map<std::string, CssValue> resolvePseudo(
    const Stylesheet& sheet,
    const ElementInfo& element,
    PseudoElement pseudo,
    const Viewport& vp = {},
    const std::string& pseudoName = {}) {
  return resolve(sheet, element, vp, pseudo, pseudoName);
}

inline float evalEasing(float t, const std::string& easing) {
  t = std::max(0.0f, std::min(1.0f, t));
  std::string e = toLower(trim(easing));
  if (e.empty() || e == "linear") return t;
  if (e == "ease-in") return t * t * t;
  if (e == "ease-out") { float u = 1.0f - t; return 1.0f - u * u * u; }
  if (e == "ease-in-out") return (t < 0.5f) ? (4.0f * t * t * t) : (1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) / 2.0f);
  if (e == "ease") return t * t * (3.0f - 2.0f * t);
  if (e.rfind("steps(", 0) == 0 && e.back() == ')') {
    auto parts = splitDelim(e.substr(6, e.size() - 7), ',');
    int n = std::max(1, std::atoi(parts[0].c_str()));
    std::string pos = parts.size() > 1 ? toLower(trim(parts[1])) : "end";
    if (t >= 1.0f) return 1.0f;
    float s = t * static_cast<float>(n);
    if (pos == "start" || pos == "jump-start") return std::min(1.0f, (std::floor(s) + 1.0f) / static_cast<float>(n));
    if (pos == "jump-none") return std::min(1.0f, std::floor(s) / static_cast<float>(std::max(1, n - 1)));
    if (pos == "jump-both") return std::min(1.0f, (std::floor(s) + 1.0f) / static_cast<float>(n + 1));
    return std::floor(s) / static_cast<float>(n);
  }
  if (e.rfind("cubic-bezier(", 0) == 0 && e.back() == ')') {
    auto parts = splitDelim(e.substr(13, e.size() - 14), ',');
    if (parts.size() == 4) {
      float x1 = std::strtof(parts[0].c_str(), nullptr);
      float y1 = std::strtof(parts[1].c_str(), nullptr);
      float x2 = std::strtof(parts[2].c_str(), nullptr);
      float y2 = std::strtof(parts[3].c_str(), nullptr);
      float lo = 0.0f, hi = 1.0f, u = t;
      auto bez = [](float a, float b, float s) {
        float inv = 1.0f - s;
        return 3.0f * inv * inv * s * a + 3.0f * inv * s * s * b + s * s * s;
      };
      for (int iter = 0; iter < 24; ++iter) {
        u = 0.5f * (lo + hi);
        if (bez(x1, x2, u) < t) lo = u;
        else hi = u;
      }
      return bez(y1, y2, u);
    }
  }
  return t;
}

inline std::string interpolateHexColor(const std::string& c1, const std::string& c2, float t) {
  if (c1.size() != 9 || c2.size() != 9 || c1[0] != '#' || c2[0] != '#') return (t < 0.5f) ? c1 : c2;
  auto chanAt = [](const std::string& h, size_t pos) {
    return static_cast<float>(std::strtol(h.substr(pos, 2).c_str(), nullptr, 16)) / 255.0f;
  };
  float a1 = chanAt(c1, 7), a2 = chanAt(c2, 7);
  float a = a1 + (a2 - a1) * t;
  auto lerpPremul = [&](size_t pos) {
    if (a <= 1e-6f) return toHexByte(0);
    float p1 = chanAt(c1, pos) * a1;
    float p2 = chanAt(c2, pos) * a2;
    float unpremul = (p1 + (p2 - p1) * t) / a;
    return toHexByte(static_cast<int>(std::lround(unpremul * 255.0f)));
  };
  return "#" + lerpPremul(1) + lerpPremul(3) + lerpPremul(5) + toHexByte(static_cast<int>(std::lround(a * 255.0f)));
}

inline std::unordered_map<std::string, CssValue> sampleKeyframes(
    const Stylesheet& sheet,
    const std::string& name,
    float progress,
    float baseFontSize = 16.0f,
    const Viewport& vp = {},
    const std::string& easing = "linear") {
  std::unordered_map<std::string, CssValue> out;
  auto it = sheet.keyframes.find(name);
  if (it == sheet.keyframes.end() || it->second.stops.empty()) return out;
  const auto& stops = it->second.stops;
  float t = evalEasing(progress, easing);

  const KeyframeStop* prev = &stops.front();
  const KeyframeStop* next = &stops.back();
  for (size_t i = 0; i < stops.size(); ++i) {
    if (stops[i].offset <= t) prev = &stops[i];
    if (stops[i].offset >= t) { next = &stops[i]; break; }
  }
  float span = next->offset - prev->offset;
  float localT = (span > 1e-6f) ? ((t - prev->offset) / span) : 0.0f;

  std::unordered_map<std::string, std::string> keyframeVars;
  for (const auto& [k, d] : sheet.variables) keyframeVars[k] = d.value;
  for (const auto& mrv : sheet.mediaVariables) {
    if (!mediaGroupsMatch(mrv.mediaGroups, vp)) continue;
    for (const auto& d : mrv.declarations) keyframeVars[d.property] = d.value;
  }

  auto buildMap = [&](const KeyframeStop& st) {
    std::unordered_map<std::string, CssValue> m;
    for (const auto& d : st.declarations) {
      std::string resolvedVal = resolveVariables(d.value, keyframeVars);
      for (const auto& [ep, ev] : expandShorthand(d.property, resolvedVal)) {
        CssValue v = parseValue(ep, ev, baseFontSize, sheet.rootFontSize, sheet.fontScale, vp);
        if (v.kind != CssValue::Kind::Unsupported) m[toCamelCase(ep)] = v;
      }
    }
    return m;
  };
  auto mPrev = buildMap(*prev);
  auto mNext = buildMap(*next);
  for (const auto& [k, vp1] : mPrev) {
    auto nit = mNext.find(k);
    if (nit != mNext.end() && vp1.isNumber() && nit->second.isNumber()) {
      CssValue interp = vp1;
      interp.number = vp1.number + (nit->second.number - vp1.number) * localT;
      interp.raw = std::to_string(interp.number);
      out[k] = interp;
    } else if (nit != mNext.end() && vp1.kind == CssValue::Kind::Color && nit->second.kind == CssValue::Kind::Color) {
      CssValue interp = vp1;
      interp.raw = interpolateHexColor(vp1.raw, nit->second.raw, localT);
      out[k] = interp;
    } else {
      out[k] = (localT < 0.5f || nit == mNext.end()) ? vp1 : nit->second;
    }
  }
  for (const auto& [k, vn] : mNext) {
    if (out.find(k) == out.end()) out[k] = vn;
  }
  return out;
}

inline std::vector<std::string> splitClassNames(const std::string& className) {
  return splitWords(className);
}

}
