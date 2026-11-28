# Сборка лаунчера Windows

В Developer PowerShell for Visual Studio с Node.js, MSVC v143 и установленным vcpkg задайте `VCPKG_ROOT` и из корня проекта выполните:

```powershell
msbuild launcher/launcher.vcxproj /p:Configuration=Release /p:Platform=x64
```

MSBuild собирает React-интерфейс и встраивает его как ресурс в `x64/Release/launcher.exe`. Для запуска нужен Microsoft Edge WebView2 Runtime. Обновление лаунчера производится установкой новой сборки вручную.
