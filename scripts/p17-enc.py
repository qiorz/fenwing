p='/mnt/d/dsh/githubupload/fenwing/README.md'
b=open(p,'rb').read()
try:
    b.decode('utf-8'); print('README: valid UTF-8')
except Exception as e:
    print('README: NOT UTF-8:', e)
print(b[:120])
