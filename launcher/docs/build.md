# Сборка лаунчера Windows

В Developer PowerShell for Visual Studio с Node.js, MSVC v143 и установленным vcpkg задайте `VCPKG_ROOT` и выполните из корня проекта:

```powershell
msbuild launcher/launcher.vcxproj /p:Configuration=Release /p:Platform=x64
```

Проект собирает React-интерфейс и встраивает его в `x64/Release/launcher.exe` как ресурсы Windows. zlib и WebView2Loader линкуются статически. Для запуска интерфейса достаточно `launcher.exe` и установленного Microsoft Edge WebView2 Runtime.

Для запуска игры отдельный рантайм не нужен: лаунчер сам запускает `SanAndreas.exe` из папки установки и внедряет `orvex-client-samp.dll`, которая должна лежать в корне этой папки рядом с `Gameface/`.
