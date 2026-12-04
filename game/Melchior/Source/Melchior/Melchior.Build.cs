using System.IO;
using UnrealBuildTool;

// Modulo di gioco. Contiene anche le nostre librerie C++ (simulatore di volo, statistiche, HUD, comandi, nucleo del mondo, audio), collegate
// dalle cartelle del repository in Private/Core: su Linux Unreal compila ogni modulo come libreria separata con i
// simboli nascosti, e le nostre librerie non hanno le macro di esportazione di Unreal. Il codice resta uno solo.
public class Melchior : ModuleRules
{
	public Melchior(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "Landscape", "Json", "AudioMixer" });
		if (Target.bBuildEditor) PrivateDependencyModuleNames.AddRange(new string[] { "UnrealEd", "StaticMeshEditor" });

		string Repo = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "..", ".."));
		PublicIncludePaths.AddRange(new string[] {
			Path.Combine(Repo, "sim", "include"),
			Path.Combine(Repo, "stats", "include"),
			Path.Combine(Repo, "hud", "include"),
			Path.Combine(Repo, "input", "include"),
			Path.Combine(Repo, "world", "include"),
			Path.Combine(Repo, "audio", "include"),
		});

		// Le librerie usano eccezioni della libreria standard; niente intestazioni precompilate (porterebbero le macro
		// di Unreal nel nostro codice) e niente compilazione per blocchi (funzioni ausiliarie omonime in file diversi).
		bEnableExceptions = true;
		PCHUsage = PCHUsageMode.NoPCHs;
		bUseUnity = false;
		CppStandard = CppStandardVersion.Cpp20;
		CppCompileWarningSettings.ShadowVariableWarningLevel = WarningLevel.Warning;
	}
}
