// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;
using System.IO;

public class RLOOP_RobotArena : ModuleRules
{
	public RLOOP_RobotArena(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
	
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "UMG" });

		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore", "NNE", "Json" });

        string ProjectRoot = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", ".."));
        // Shipping under Play/ shares the repository's data. Development playtests
        // still need their own offline snapshot. Keep staging and lookup in sync.
        bool bSharedPlayData = Target.Platform == UnrealTargetPlatform.Win64 &&
            Target.Type == TargetType.Game && Target.Configuration == UnrealTargetConfiguration.Shipping;
        PrivateDefinitions.Add("RLOOP_SHARED_PLAY_DATA=" + (bSharedPlayData ? "1" : "0"));
        if (!bSharedPlayData)
            RuntimeDependencies.Add(Path.Combine(ProjectRoot, "Maps", "Maps.json"), StagedFileType.NonUFS);

        if (Target.Platform == UnrealTargetPlatform.Win64)
        {
            string OrtRoot = Path.Combine(ProjectRoot, "ThirdParty", "ONNXRuntime", "1.22.0");
            string Header = Path.Combine(OrtRoot, "include", "onnxruntime_c_api.h");
            string Dll = Path.Combine(OrtRoot, "bin", "RloopOnnxRuntime.dll");
            if (!File.Exists(Header) || !File.Exists(Dll))
                throw new BuildException("Missing native ONNX Runtime. Run powershell -ExecutionPolicy Bypass -File Scripts/SetupOnnxRuntime.ps1 from the repository root.");
            PrivateDefinitions.Add("RLOOP_WITH_NATIVE_ORT=1");
            PublicSystemIncludePaths.Add(Path.Combine(OrtRoot, "include"));
            PublicSystemLibraries.Add("bcrypt.lib");
            // Explicitly loaded by absolute path, no import lib or NNE DLL fallback.
            RuntimeDependencies.Add(Dll, StagedFileType.NonUFS);
            string SharedProvider = Path.Combine(OrtRoot, "bin", "onnxruntime_providers_shared.dll");
            if (File.Exists(SharedProvider)) RuntimeDependencies.Add(SharedProvider, StagedFileType.NonUFS);
            foreach (string Notice in Directory.GetFiles(Path.Combine(OrtRoot, "notices")))
                RuntimeDependencies.Add(Notice, StagedFileType.NonUFS);

            string Models = Path.Combine(ProjectRoot, "Models");
            if (!bSharedPlayData && Directory.Exists(Models))
                foreach (string FilePath in Directory.GetFiles(Models, "*", SearchOption.AllDirectories))
                    if (Path.GetExtension(FilePath) == ".onnx" || Path.GetExtension(FilePath) == ".json")
                        RuntimeDependencies.Add(FilePath, StagedFileType.NonUFS);
        }
        else
        {
            PrivateDefinitions.Add("RLOOP_WITH_NATIVE_ORT=0");
        }

        if (Target.bBuildEditor)
        {
            PrivateDependencyModuleNames.AddRange(new string[] { "UnrealEd", "UMGEditor", "AssetTools", "Kismet" });
        }

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
		
		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
