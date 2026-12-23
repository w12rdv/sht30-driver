// sensord.c —— D35：极简采样守护，每 10 秒读一次 /dev/sht30，追加到 data.csv
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>

#define DEV_PATH "/dev/sht30"
#define CSV_PATH "/var/lib/sensord/data.csv"
#define PERIOD   10

static volatile sig_atomic_t g_stop = 0;

static void on_signal(int sig)
{
	(void)sig;
	g_stop = 1;
}

/* 读一行 "temp=16.476C rh=62.063%"，成功返回 0 */
static int read_sensor(double *t, double *rh)
{
	char buf[64];
	int fd, n;

	fd = open(DEV_PATH, O_RDONLY);
	if (fd < 0)
		return -1;
	n = read(fd, buf, sizeof(buf) - 1);
	close(fd);
	if (n <= 0)
		return -1;
	buf[n] = '\0';
	return sscanf(buf, "temp=%lfC rh=%lf%%", t, rh) == 2 ? 0 : -1;
}

int main(void)
{
	FILE *fp;
	struct sigaction sa;

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_signal;
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);

	fp = fopen(CSV_PATH, "a");
	if (!fp) {
		perror("fopen " CSV_PATH);
		return 1;
	}

	while (!g_stop) {
		double t = 0, rh = 0;
		time_t now = time(NULL);

		if (read_sensor(&t, &rh) == 0) {
			char ts[32];
			struct tm tm;

			localtime_r(&now, &tm);
			strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm);
			fprintf(fp, "%s,%.3f,%.3f\n", ts, t, rh);
			fflush(fp);
			printf("%s temp=%.3f rh=%.3f\n", ts, t, rh);
			fflush(stdout);
		} else {
			fprintf(stderr, "read %s failed: %s\n", DEV_PATH,
				strerror(errno));
			fflush(stderr);
		}

		/* 睡到下一个 10 秒；每秒醒一次，收到 SIGTERM 能马上退 */
		while (!g_stop && time(NULL) - now < PERIOD)
			sleep(1);
	}

	fclose(fp);
	return 0;
}
