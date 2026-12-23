/* query.c —— D36：查温度超过某个阈值的记录 */
#include <stdio.h>
#include <stdlib.h>
#include <sqlite3.h>

int main(int argc, char **argv)
{
	sqlite3 *db;
	sqlite3_stmt *st;
	double th;
	int rc;

	if (argc != 2) {
		fprintf(stderr, "用法：%s 温度阈值\n", argv[0]);
		return 1;
	}
	th = atof(argv[1]);

	rc = sqlite3_open("/var/lib/sensord/sensord.db", &db);
	if (rc != SQLITE_OK) {
		fprintf(stderr, "打开失败：%s\n", sqlite3_errmsg(db));
		return 1;
	}

	rc = sqlite3_prepare_v2(db,
		"SELECT ts, temp, humi FROM sample WHERE temp > ? ORDER BY ts",
		-1, &st, NULL);
	if (rc != SQLITE_OK) {
		fprintf(stderr, "SQL 错误：%s\n", sqlite3_errmsg(db));
		sqlite3_close(db);
		return 1;
	}

	/* 参数用 ? 占位，不要用 sprintf 拼字符串 */
	sqlite3_bind_double(st, 1, th);

	while (sqlite3_step(st) == SQLITE_ROW) {
		printf("%s %.2f %.2f\n",
		       (const char *)sqlite3_column_text(st, 0),
		       sqlite3_column_double(st, 1),
		       sqlite3_column_double(st, 2));
	}

	sqlite3_finalize(st);
	sqlite3_close(db);
	return 0;
}
