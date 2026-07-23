#include "Tools/CTMaterialUtilityTool.h"

#include "InteractiveToolManager.h"

#include "Tools/CTToolUtils.h"
#include "Tools/GSToolUtils.h"
#include "MeshScene/DynamicMeshSO.h"
#include "MeshScene/GSMaterial.h"
#include "GSToolsSystem.h"

#include "UObject/StrongObjectPtr.h"
#include "ImageCore.h"


using namespace UE::Geometry;
using namespace GS;

#define LOCTEXT_NAMESPACE "UCTMaterialUtilityTool"


namespace
{
	// Bounds for the resolution dropdown. Bump MaxTextureSize if/when content needs larger textures.
	constexpr int32 MinTextureSize = 64;
	constexpr int32 MaxTextureSize = 8192;

	// Full set of standard square sizes offered for the new texture, smallest to largest.
	TArray<int32> ComputeStandardSizes()
	{
		TArray<int32> Sizes;
		for (int32 S = MinTextureSize; S <= MaxTextureSize; S *= 2) {
			Sizes.Add(S);
		}
		return Sizes;
	}

	// Allocate a W x H BGRA8/sRGB image flood-filled with a single color. BGRA8/sRGB matches what the
	// runtime texture-edit tools use, so painting on the result later needs no format conversion.
	FImage CreateFilledImage(int W, int H, FColor Fill)
	{
		FImage Img;
		Img.Init(W, H, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
		FColor* Px = (FColor*)Img.RawData.GetData();
		const int64 N = (int64)W * (int64)H;
		for (int64 i = 0; i < N; ++i) Px[i] = Fill;
		return Img;
	}
}


/**
 * Records assignment of a new UGSMaterialSet onto the target SO (or reverting to the previous,
 * possibly-null one). The Strong refs keep the UObjects alive across the undo stack even when
 * neither edge of the change is referenced from the live scene graph. SetMaterialSet rebuilds the
 * render material instances on both edges, so the texture re-uploads automatically.
 */
class FCTMaterialUtility_SetMaterialSetChange : public FToolCommandChange
{
public:
	TStrongObjectPtr<UGSMaterialSet> Before;
	TStrongObjectPtr<UGSMaterialSet> After;

	virtual void Apply(UObject* Object) override
	{
		if (UDynamicMeshSO* SO = Cast<UDynamicMeshSO>(Object))
			SO->SetMaterialSet(After.Get());
	}

	virtual void Revert(UObject* Object) override
	{
		if (UDynamicMeshSO* SO = Cast<UDynamicMeshSO>(Object))
			SO->SetMaterialSet(Before.Get());
	}

	virtual FString ToString() const override { return TEXT("FCTMaterialUtility_SetMaterialSetChange"); }
};


bool UCTMaterialUtilityToolBuilder::CanBuildTool(const FToolBuilderState& SceneState) const
{
	return (GS::GetSingleTargetMeshSO() != nullptr);
}

UInteractiveTool* UCTMaterialUtilityToolBuilder::BuildTool(const FToolBuilderState& SceneState) const
{
	UCTMaterialUtilityTool* NewTool = NewObject<UCTMaterialUtilityTool>(SceneState.ToolManager);
	NewTool->TargetWorld = SceneState.World;
	NewTool->TargetMeshSO = GS::GetSingleTargetMeshSO();
	return NewTool;
}


UCTMaterialUtilityTool::UCTMaterialUtilityTool()
{
	UInteractiveTool::SetToolDisplayName(LOCTEXT("ToolName", "Material Utility"));
}


void UCTMaterialUtilityTool::RefreshCurrentMaterialState()
{
	int NewW = 0;
	int NewH = 0;
	bool bHas = false;
	if (UGSMaterialSet* MatSet = TargetMeshSO->GetMaterialSet()) {
		bHas = true;
		if (MatSet->Materials.IsValidIndex(0) && MatSet->Materials[0]) {
			const FImage& Img = MatSet->Materials[0]->BaseColor;
			NewW = Img.GetWidth();
			NewH = Img.GetHeight();
		}
	}
	bHasMaterialSet = bHas;
	CurrentTextureWidth = NewW;
	CurrentTextureHeight = NewH;
}


void UCTMaterialUtilityTool::Setup()
{
	UInteractiveTool::Setup();

	if (!ensure(TargetMeshSO)) return;

	RefreshCurrentMaterialState();
	ResolutionSizes = ComputeStandardSizes();

	Settings = NewObject<UCTMaterialUtilityToolSettings>(this);
	Settings->RestoreProperties(this);
	if (!ResolutionSizes.Contains(Settings->TextureSize)) {
		Settings->TextureSize = 1024;
	}
	AddToolPropertySource(Settings);

	GetToolManager()->DisplayMessage(
		LOCTEXT("ToolMessage", "Create a new material for the selected object. Press Apply to create and assign it (replacing any existing material)."),
		EToolMessageLevel::UserNotification);
}


void UCTMaterialUtilityTool::OnTick(float DeltaTime)
{
	if (!TargetMeshSO) return;

	// The material can change underneath the tool without going through ApplyMaterialOperation - most
	// notably undo/redo, which the tool never sees directly. Resync the cached summary so the live
	// "Current" label stays correct.
	RefreshCurrentMaterialState();
}


void UCTMaterialUtilityTool::ResetToDefaults()
{
	GS::ResetToDefaults(Settings);
	if (!ResolutionSizes.Contains(Settings->TextureSize))
		Settings->TextureSize = 1024;
}


bool UCTMaterialUtilityTool::CanApply() const
{
	if (Settings == nullptr || TargetMeshSO == nullptr)
		return false;

	switch (Settings->Operation)
	{
		case ECTMaterialUtilityOperation::CreateNew:
			// Always valid for a target object: a fresh material can always be created.
			return true;
		default:
			return false;
	}
}


void UCTMaterialUtilityTool::ApplyMaterialOperation()
{
	if (!TargetMeshSO || !Settings || !CanApply())
		return;

	// Only one operation today: Create New. Build a fresh single-material GSMaterialSet whose
	// BaseColor texture is flood-filled with the chosen color, and assign it to the target.
	const int Size = Settings->TextureSize;

	// RGB comes from the color picker (sRGB-encoded); the picker's own alpha is ignored so the
	// dedicated Alpha slider fully controls the fill's opacity.
	FColor FillColor = Settings->BaseColorRGB.ToFColor(/*bSRGB=*/true);
	FillColor.A = (uint8)FMath::Clamp(Settings->BaseColorAlpha, 0, 255);

	UGSMaterialSet* OldMatSet = TargetMeshSO->GetMaterialSet();

	UGSMaterialSet* NewMatSet = NewObject<UGSMaterialSet>(TargetMeshSO);
	UGSMaterial* NewMat = NewObject<UGSMaterial>(NewMatSet);
	NewMat->MaterialType = EGSMaterialType::BaseColorOnly;
	NewMat->BaseColor = CreateFilledImage(Size, Size, FillColor);
	NewMatSet->Materials.Add(NewMat);

	GS::BeginChanges(LOCTEXT("MaterialUtility", "Create Material"));

	// SetMaterialSet builds the render material instance (uploading the BaseColor texture) for the
	// new material, so no explicit RefreshMaterialInstance is needed here.
	TargetMeshSO->SetMaterialSet(NewMatSet);

	TUniquePtr<FCTMaterialUtility_SetMaterialSetChange> MatSetChange =
		MakeUnique<FCTMaterialUtility_SetMaterialSetChange>();
	MatSetChange->Before = TStrongObjectPtr<UGSMaterialSet>(OldMatSet);
	MatSetChange->After  = TStrongObjectPtr<UGSMaterialSet>(NewMatSet);
	GS::AddChange(TargetMeshSO, MoveTemp(MatSetChange),
		LOCTEXT("MaterialUtilityMatSet", "Create Material"), true);

	GS::EndChanges();

	RefreshCurrentMaterialState();

	GetToolManager()->DisplayMessage(
		LOCTEXT("CreatedMsg", "New material created and assigned."),
		EToolMessageLevel::UserNotification);
}


void UCTMaterialUtilityTool::Shutdown(EToolShutdownType ShutdownType)
{
	if (Settings) Settings->SaveProperties(this);

	// Complete-style tool: all edits were applied immediately by ApplyMaterialOperation (each with
	// its own undo transaction), so there is nothing to commit or roll back here.
	UInteractiveTool::Shutdown(ShutdownType);
}


#undef LOCTEXT_NAMESPACE
