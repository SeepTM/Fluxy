param([Parameter(Mandatory)] [string]$Scratch)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$dir=(Resolve-Path $Scratch).Path
$flags=(pkg-config --cflags --libs Qt6Core) -split ' '
foreach($name in 'before','after'){
    $worker=if($name -eq 'before'){"$dir/NativeAppProxyWorker.cpp"}else{"$root/src/gharqad/ui/setting/NativeAppProxyWorker.cpp"}
    $opt=@();if($name -eq 'after'){$opt+='-DFLUX_DEFERRED'}
    $define='-DWORKER_PATH="'+$worker.Replace('\','/')+'"'
    g++ -std=c++20 -O1 -DNDEBUG "-I$root/src" "-I$root/src/gharqad/ui/setting" $define @opt "$PSScriptRoot/ownership.cpp" "$root/src/gharqad/ui/setting/NativeAppProxyUdpRelay.cpp" -o "$dir/$name.exe" @flags -lws2_32 -liphlpapi -lpsapi *> "$dir/$name-build.log"
    if($LASTEXITCODE){throw "compile $name failed"}
    & "$dir/$name.exe"
    if($LASTEXITCODE){throw "failed $name ($LASTEXITCODE)"}
}