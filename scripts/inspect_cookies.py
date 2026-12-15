import sqlite3
for f in ['/mnt/d/ff-ohos/logs/profile_backup_20260220/profile/cookies.sqlite',
          '/mnt/d/ff-ohos/logs/cookies_now.sqlite']:
    try:
        c = sqlite3.connect('file:' + f + '?mode=ro', uri=True)
        n = c.execute('select count(*) from moz_cookies').fetchone()[0]
        rows = c.execute("select host,name,length(value) from moz_cookies where host like '%bilibili%'").fetchall()
        print(f, 'total', n, 'bili_rows', len(rows))
        for r in rows[:20]:
            print('  ', r)
    except Exception as e:
        print(f, 'ERR', e)
