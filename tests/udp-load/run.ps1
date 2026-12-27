param([Parameter(Mandatory)] [string]$Scratch,[switch]$Churn,[switch]$CompareR2)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$dir=(Resolve-Path $Scratch).Path
$flags=(pkg-config --cflags --libs Qt6Core) -split ' '
foreach($name in 'before','after'){
    $worker=if($name -eq 'before'){"$dir/NativeAppProxyWorker.cpp"}else{"$root/src/gharqad/ui/setting/NativeAppProxyWorker.cpp"}
    $opt=@();if($name -eq 'after'){$opt+='-DOPTIMIZED'}
    if($CompareR2 -and $name -eq 'before'){$opt+='-DOPTIMIZED'}
    if($name -eq 'after'){$opt+='-DFLUX_R3';$opt+='-DFLUX_DEFERRED'}
    $define='-DWORKER_PATH="'+$worker.Replace('\','/')+'"'
    g++ -std=c++20 -O1 -DNDEBUG "-I$root/src" "-I$root/src/gharqad/ui/setting" $define @opt "$PSScriptRoot/load.cpp" "$root/src/gharqad/ui/setting/NativeAppProxyUdpRelay.cpp" -o "$dir/$name.exe" @flags -lws2_32 -liphlpapi -lpsapi *> "$dir/$name-build.log"
    if($LASTEXITCODE){throw "compile $name failed"}
}
foreach($name in 'before','after','after','before','before','after'){
    $testArgs=@();if($Churn){$testArgs+="churn"}
    if($CompareR2 -and !$Churn){$testArgs+='burst'}
    $result=& "$dir/$name.exe" @testArgs
    "$name $result"
    if($LASTEXITCODE){throw "failed $name ($LASTEXITCODE)"}
}
