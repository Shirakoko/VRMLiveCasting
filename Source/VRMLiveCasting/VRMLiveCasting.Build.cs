using UnrealBuildTool;
using System.IO;
public class VRMLiveCasting : ModuleRules
{
    public VRMLiveCasting(ReadOnlyTargetRules target) : base(target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        bUseUnity = false;
        PublicDependencyModuleNames.AddRange(new string[] {
            "Core", "CoreUObject", "Engine", "InputCore", "Slate", "SlateCore", "ApplicationCore",
            "Sockets", "Networking", "Json", "AnimGraphRuntime", "VRM4U", "VRM4ULoader"
        });
        PublicSystemLibraries.AddRange(new[] { "Comdlg32.lib", "D3D11.lib", "Dwmapi.lib", "RuntimeObject.lib", "WindowsApp.lib", "Shell32.lib", "Gdi32.lib", "Ole32.lib", "Mmdevapi.lib", "Crypt32.lib" });
        PrivateDependencyModuleNames.AddRange(new[] { "ImageWrapper", "ImageCore", "JsonUtilities", "RHI", "RenderCore" });
        bEnableExceptions = true; // C++/WinRT translates capture HRESULTs to exceptions.
        string CppWinRT = Path.Combine(target.WindowsPlatform.WindowsSdkDir ?? "", "Include",
            target.WindowsPlatform.WindowsSdkVersion ?? "", "cppwinrt");
        if (!Directory.Exists(CppWinRT))
            throw new BuildException("Install the C++/WinRT headers from the Windows SDK.");
        PublicSystemIncludePaths.Add(CppWinRT);
        string WebP = Path.Combine(ModuleDirectory, "../../Tracker/libwebp-1.6.0-windows-x64");
        if (!File.Exists(Path.Combine(WebP, "lib/libwebp.lib")))
            throw new BuildException("Run Tools/SetupWebP.ps1 to install the pinned Win64 libwebp dependency.");
        PublicSystemIncludePaths.Add(Path.Combine(WebP, "include"));
        PublicAdditionalLibraries.Add(Path.Combine(WebP, "lib/libwebp.lib"));
        string FFmpeg = Path.Combine(ModuleDirectory, "../../ThirdParty/FFmpeg/ffmpeg-n8.1.4-42-g989534991c-win64-lgpl-shared-8.1");
        if (!File.Exists(Path.Combine(FFmpeg, "lib", "avcodec.lib")))
            throw new BuildException("Run Tools/SetupFFmpeg.ps1 to install the pinned FFmpeg SDK.");
        PublicSystemIncludePaths.Add(Path.Combine(FFmpeg, "include"));
        foreach (string module in new[] { "avcodec", "avformat", "avutil", "swresample", "swscale" })
        {
            PublicAdditionalLibraries.Add(Path.Combine(FFmpeg, "lib", module + ".lib"));
            foreach (string dll in Directory.GetFiles(Path.Combine(FFmpeg, "bin"), module + "-*.dll"))
                RuntimeDependencies.Add(Path.Combine("$(BinaryOutputDir)", Path.GetFileName(dll)), dll);
        }
    }
}
