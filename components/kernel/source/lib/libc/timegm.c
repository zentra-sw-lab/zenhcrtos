#include <errno.h>
#include <limits.h>
#include <time.h>

static long long floor_div(long long a, long long b)
{
	long long q = a / b;
	long long r = a % b;

	if (r != 0 && ((r > 0) != (b > 0)))
		q--;

	return q;
}

static int is_leap_year(int year)
{
	return ((year % 4) == 0 && (year % 100) != 0) || ((year % 400) == 0);
}

static int yday_from_ymd(int year, int month, int day)
{
	static const int days_before_month[2][12] = {
		{ 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 },
		{ 0, 31, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335 },
	};
	int leap = is_leap_year(year);

	return days_before_month[leap][month - 1] + day - 1;
}

static long long days_from_civil(long long year, unsigned month, unsigned day)
{
	year -= month <= 2;
	long long era = floor_div(year, 400);
	unsigned yoe = (unsigned)(year - era * 400);
	unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
	unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

	return era * 146097 + (long long)doe - 719468;
}

static void civil_from_days(long long days, int *year, int *month, int *day)
{
	long long z = days + 719468;
	long long era = floor_div(z, 146097);
	unsigned doe = (unsigned)(z - era * 146097);
	unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	long long y = (long long)yoe + era * 400;
	unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	unsigned mp = (5 * doy + 2) / 153;
	unsigned d = doy - (153 * mp + 2) / 5 + 1;
	unsigned m = mp + (mp < 10 ? 3 : -9);

	y += (m <= 2);
	*year = (int)y;
	*month = (int)m;
	*day = (int)d;
}

time_t timegm(struct tm *tm)
{
	long long year;
	long long month;
	long long hour;
	long long minute;
	long long second;
	long long carry;
	long long days;
	long long epoch;
	long long max;
	long long min;
	int norm_year;
	int norm_month;
	int norm_day;
	int wday;

	if (tm == NULL) {
		errno = EINVAL;
		return (time_t)-1;
	}

	year = (long long)tm->tm_year + 1900;
	month = tm->tm_mon;
	carry = floor_div(month, 12);
	year += carry;
	month -= carry * 12;
	if (month < 0) {
		month += 12;
		year--;
	}
	month += 1;

	second = tm->tm_sec;
	carry = floor_div(second, 60);
	second -= carry * 60;

	minute = (long long)tm->tm_min + carry;
	carry = floor_div(minute, 60);
	minute -= carry * 60;

	hour = (long long)tm->tm_hour + carry;
	carry = floor_div(hour, 24);
	hour -= carry * 24;

	days = days_from_civil(year, (unsigned)month, 1) + ((long long)tm->tm_mday - 1) + carry;
	epoch = days * 86400 + hour * 3600 + minute * 60 + second;

	if (sizeof(time_t) == 4) {
		max = INT_MAX;
		min = INT_MIN;
	} else if (sizeof(time_t) == 2) {
		max = SHRT_MAX;
		min = SHRT_MIN;
	} else if (sizeof(time_t) < sizeof(long long)) {
		max = LONG_MAX;
		min = LONG_MIN;
	} else {
		max = 0;
		min = 0;
	}

	if (sizeof(time_t) < sizeof(long long)) {
		if (epoch < min || epoch > max) {
			errno = EOVERFLOW;
			return (time_t)-1;
		}
	}

	civil_from_days(days, &norm_year, &norm_month, &norm_day);
	wday = (int)((days + 4) % 7);
	if (wday < 0)
		wday += 7;

	tm->tm_year = norm_year - 1900;
	tm->tm_mon = norm_month - 1;
	tm->tm_mday = norm_day;
	tm->tm_hour = (int)hour;
	tm->tm_min = (int)minute;
	tm->tm_sec = (int)second;
	tm->tm_wday = wday;
	tm->tm_yday = yday_from_ymd(norm_year, norm_month, norm_day);
	tm->tm_isdst = 0;

	return (time_t)epoch;
}
