// M3 gate: every Blender pipeline asset (Art/Manifests/*.json) exists in Unreal with exactly the
// authored geometry. Runs in a fresh process, so it sees the saved, fully built meshes (the import
// commandlet itself can only check bounds while meshes rebuild asynchronously).

#include "Tests/RueTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Exploration/RueFlightModel.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Rendering/RueAssets.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRueGeneratedMeshesTest, "RUE.Assets.GeneratedMeshes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRueGeneratedMeshesTest::RunTest(const FString& Parameters)
{
	const FString ManifestDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Art/Manifests"));
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(ManifestDir / TEXT("*.json")), true, false);
	TestTrue(TEXT("manifests found"), Files.Num() >= 7);

	for (const FString& File : Files)
	{
		FString Text;
		TSharedPtr<FJsonObject> Manifest;
		if (!FFileHelper::LoadFileToString(Text, *(ManifestDir / File)) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Manifest) || !Manifest.IsValid())
		{
			AddError(TEXT("unreadable manifest ") + File);
			continue;
		}
		const FString Asset = Manifest->GetStringField(FStringView(TEXT("asset")));
		const TSharedPtr<FJsonObject> Validation = Manifest->GetObjectField(FStringView(TEXT("validation")))->GetObjectField(FStringView(Asset));
		TestTrue(Asset + TEXT(": Blender validation passed"), Validation->GetBoolField(FStringView(TEXT("passed"))));

		const UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Rue::Assets::GeneratedMeshPath(*Asset));
		if (!TestNotNull(*(Asset + TEXT(": imported static mesh")), Mesh))
		{
			continue;
		}
#if WITH_EDITOR
		TestFalse(Asset + TEXT(": Nanite disabled (exact authored geometry)"), Mesh->IsNaniteEnabled());
#else
		// Game builds have no build settings, only render data: a Nanite-disabled mesh carries no Nanite data.
		TestFalse(Asset + TEXT(": no Nanite render data (exact authored geometry)"), Mesh->HasValidNaniteData());
#endif
		TestEqual(Asset + TEXT(": LOD0 triangles = Blender"), Mesh->GetNumTriangles(0), static_cast<int32>(Validation->GetNumberField(FStringView(TEXT("triangles")))));
		TestEqual(Asset + TEXT(": material slots = Blender"), Mesh->GetStaticMaterials().Num(), static_cast<int32>(Validation->GetNumberField(FStringView(TEXT("materialSlots")))));

		// Blender (x, y, z) m -> Unreal (x, -y, z) cm.
		const TArray<TSharedPtr<FJsonValue>>& Min = Validation->GetArrayField(FStringView(TEXT("boundsMinM")));
		const TArray<TSharedPtr<FJsonValue>>& Max = Validation->GetArrayField(FStringView(TEXT("boundsMaxM")));
		const FVector ExpectedMin(Min[0]->AsNumber() * 100.0, -Max[1]->AsNumber() * 100.0, Min[2]->AsNumber() * 100.0);
		const FVector ExpectedMax(Max[0]->AsNumber() * 100.0, -Min[1]->AsNumber() * 100.0, Max[2]->AsNumber() * 100.0);
		const FBox Box = Mesh->GetBoundingBox();
		const double Tolerance = 0.01 * (ExpectedMax - ExpectedMin).GetMax() + 0.5;
		TestTrue(FString::Printf(TEXT("%s: bounds %s vs expected %s / %s"), *Asset, *Box.ToString(), *ExpectedMin.ToString(), *ExpectedMax.ToString()),
			Box.Min.Equals(ExpectedMin, Tolerance) && Box.Max.Equals(ExpectedMax, Tolerance));

		// M14: production assets sample their baked PBR maps through the generated lit material.
		const TSharedPtr<FJsonObject>* Textures = nullptr;
		if (Manifest->TryGetObjectField(FStringView(TEXT("textures")), Textures))
		{
			const FString MaterialPath = FString::Printf(TEXT("/Game/Generated/Materials/Assets/M_%s.M_%s"), *Asset.RightChop(3), *Asset.RightChop(3));
			const UMaterialInterface* Assigned = Mesh->GetMaterial(0);
			TestTrue(Asset + TEXT(": uses its generated PBR material ") + MaterialPath, Assigned && Assigned->GetPathName() == MaterialPath);
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : (*Textures)->Values)
			{
				const FString Base = FPaths::GetBaseFilename(Entry.Value->AsObject()->GetStringField(FStringView(TEXT("path"))));
				const FString TexturePath = FString::Printf(TEXT("/Game/Generated/Textures/Assets/%s/%s.%s"), *Asset, *Base, *Base);
				const UTexture2D* Texture = LoadObject<UTexture2D>(nullptr, *TexturePath);
				if (!TestNotNull(*(Asset + TEXT(": texture ") + Entry.Key), Texture))
				{
					continue;
				}
				bool bSettings = true;
				if (Entry.Key == TEXT("Normal"))
				{
					bSettings = Texture->CompressionSettings == TC_Normalmap && !Texture->SRGB;
#if WITH_EDITORONLY_DATA
					bSettings = bSettings && Texture->bFlipGreenChannel; // Blender bakes OpenGL normals
#endif
				}
				else if (Entry.Key == TEXT("ORM"))
				{
					bSettings = Texture->CompressionSettings == TC_Masks && !Texture->SRGB;
				}
				else
				{
					bSettings = Texture->CompressionSettings == TC_Default && Texture->SRGB;
				}
				TestTrue(Asset + TEXT(": ") + Entry.Key + TEXT(" import settings (Normal: BC5, green flipped; ORM: linear masks; colour maps: sRGB)"), bSettings);
			}
		}
		double Clearance = 0.0;
		if (Manifest->TryGetNumberField(FStringView(TEXT("landingClearanceM")), Clearance))
		{
			const double Tuned = FRueFlightTuning().ClearanceM;
			TestTrue(FString::Printf(TEXT("%s: flight clearance %.3f m rests the pads on the ground (soles %.4f m below the pivot)"), *Asset, Tuned, Clearance),
				Tuned >= Clearance && Tuned < Clearance + 0.05);
		}
	}
	return true;
}

#endif
