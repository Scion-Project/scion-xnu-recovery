/* SPDX-License-Identifier: MIT-0 */
/* The few functions stb_truetype calls. floor, ceil and sqrt are one arm64 instruction each; the rest are used only
 * by its signed-distance-field path, which the recovery does not take, and are accurate to a few ulps anyway. */
#include <math.h>

double floor(double x) { return __builtin_floor(x); }
double ceil(double x) { return __builtin_ceil(x); }
double sqrt(double x) { return __builtin_sqrt(x); }
double fabs(double x) { return __builtin_fabs(x); }
double fmod(double x, double y) { return y == 0 ? 0 : x - __builtin_trunc(x / y) * y; }

static double exp_(double x)
{
	/* e^x = 2^k * e^r, |r| <= ln2/2 */
	double k = __builtin_floor(x / 0.6931471805599453 + 0.5), r = x - k * 0.6931471805599453, t = 1, s = 1;
	for (int i = 1; i < 20; i++) { t *= r / i; s += t; }
	long long e = (long long)k;
	while (e > 0) { s *= 2; e--; }
	while (e < 0) { s /= 2; e++; }
	return s;
}

static double log_(double x)
{
	/* x = m * 2^e, m in [1, 2); ln m by atanh series */
	int e = 0;
	while (x >= 2) { x /= 2; e++; }
	while (x < 1) { x *= 2; e--; }
	double y = (x - 1) / (x + 1), y2 = y * y, t = y, s = 0;
	for (int i = 1; i < 40; i += 2) { s += t / i; t *= y2; }
	return 2 * s + e * 0.6931471805599453;
}

double pow(double x, double y)
{
	if (x == 0) return y == 0 ? 1 : 0;
	if (x < 0) return (double)(long long)y == y ? (((long long)y & 1) ? -pow(-x, y) : pow(-x, y)) : 0;
	return exp_(y * log_(x));
}

double cos(double x)
{
	const double pi = 3.14159265358979323846;
	x = fmod(fabs(x), 2 * pi);
	double t = 1, s = 1, x2 = x * x;
	for (int i = 1; i < 30; i++) { t *= -x2 / ((2 * i - 1) * (2 * i)); s += t; }
	return s;
}

double acos(double x)
{
	/* Newton on cos(y) = x from y = pi/2 - x */
	if (x >= 1) return 0;
	if (x <= -1) return 3.14159265358979323846;
	double y = 1.5707963267948966 - x;
	for (int i = 0; i < 30; i++) {
		double s = sqrt(1 - cos(y) * cos(y));
		if (s < 1e-12) break;
		y += (cos(y) - x) / s;
	}
	return y;
}

