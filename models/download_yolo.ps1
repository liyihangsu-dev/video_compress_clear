[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$url = 'https://github.com/ultralytics/assets/releases/download/v8.3.0/yolov8n.onnx'
$out = 'C:\Users\libai\Desktop\video_compress_clear\models\yolov8n.onnx'
$dir = Split-Path $out
if (-not (Test-Path $dir)) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }
Write-Host "Downloading yolov8n.onnx..."
try {
    Invoke-WebRequest -Uri $url -OutFile $out -TimeoutSec 120
    $size = [math]::Round((Get-Item $out).Length / 1MB, 1)
    Write-Host "Done: $size MB -> $out"
} catch {
    Write-Host "Failed: $_"
}
