$h='C:\Program Files\Huawei\DevEco Studio\sdk\default\openharmony\toolchains\hdc.exe'
$t='192.168.1.2:38247'
$out='D:\ff-ohos\logs\hilog_stream.txt'
while($true){
  try {
    & $h -t $t shell hilog 2>&1 | Out-File -FilePath $out -Append -Encoding utf8
  } catch {}
  Start-Sleep -Seconds 1
}
