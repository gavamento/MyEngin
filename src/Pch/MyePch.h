// プリコンパイル済みヘッダー (PCH)。build\Common.props が MyeUsePch=true のプロジェクトへ /FI で強制 include する。
// 入れるのは標準ライブラリと nlohmann/json だけ (変わらない外部ヘッダー)。ここを変えると全ファイルが再コンパイルになる。
// ★Windows.h / d3d11.h は入れない: 全ファイルへ強制 include すると、読んでいなかったファイルにまで
//   near / far などのマクロや GetObject → GetObjectW の付け替えが及ぶ。パースも軽い (計測 0.3〜0.5 秒)。
// ★各ファイルは PCH に頼らず、自分が使うヘッダーを自分で include すること (PCH を外してもビルドが通る状態を保つ)。
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cctype>
#include <cfloat>
#include <charconv>
#include <chrono>
#include <climits>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <cwctype>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#include "nlohmann/json.hpp"
