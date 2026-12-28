#pragma once
#include <QtGlobal>
#include <QtMath>

namespace Metrics {
inline double g_k = 1.0;
inline void setScale(int percent) { g_k = qBound(75, percent, 150) / 100.0; }
inline double k() { return g_k; }
inline int S(int v) { return qMax(1, qRound(v * g_k)); }
}
using Metrics::S;
