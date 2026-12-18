// 色付けの見本（コードモード）
#include <string>
#include <vector>

/* ブロックコメントは
   行をまたいでも
   色が続く */
namespace sample {

constexpr int kAnswer = 42;   // 数
const char* kText = "文字列 \"escape\" も";

struct Point {
    double x = 0.0, y = 1.5e3;
};

#define SQUARE(v) ((v) * (v))

template <typename T>
T twice(const T& v) {
    return v + v;
}

int main() {
    std::vector<Point> pts{{1, 2}, {3, 4}};
    for (const auto& p : pts) {
        if (p.x > 0 && p.y != 0) return SQUARE(kAnswer);
    }
    return 0;
}

}  // namespace sample
