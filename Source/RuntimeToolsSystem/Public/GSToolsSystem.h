#pragma once

#include "InteractiveToolChange.h"
#include "Internationalization/Text.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Templates/Function.h"

class UObject;
class UMaterialInterface;
class UDynamicMeshComponent;
class UPreviewMesh;
class UWorld;

namespace GS
{

	/*
	 * Undo/Redo support
	 */

	RUNTIMETOOLSSYSTEM_API
	void BeginChanges(const FText& Description);

	RUNTIMETOOLSSYSTEM_API
	void AddChange(UObject* TargetObject, TUniquePtr<FToolCommandChange> Change, const FText& Description, bool bMarkSceneDirty);

	RUNTIMETOOLSSYSTEM_API
	void EndChanges();


	/*
	 * Mesh Rendering Setup/Config
	 */

	RUNTIMETOOLSSYSTEM_API
	void ConfigureDMCForToolSystem(UDynamicMeshComponent* DMComponent, 
		bool bEnableFlatShading = false, bool bEnableGroupColors = false);

	RUNTIMETOOLSSYSTEM_API
	void ConfigurePreviewMeshForToolSystem(UPreviewMesh* PreviewMesh, 
		bool bDefaultMaterials = true, 
		bool bEnableFlatShading = false,
		bool bEnableGroupColors = false);

	RUNTIMETOOLSSYSTEM_API
	UMaterialInterface* GetDefaultMeshMaterial();


	/*
	 * Viewport stuff
	 */
	RUNTIMETOOLSSYSTEM_API
	void BeginFocusCamera();

	RUNTIMETOOLSSYSTEM_API
	void SetCurrentDPIScale(float Scale);

	RUNTIMETOOLSSYSTEM_API
	float GetCurrentDPIScale();

	//! Returns the world the runtime tools framework is bound to (URuntimeToolsFrameworkSubsystem::TargetWorld).
	//! Prefer this over GEngine->GetWorld() in tools / tool UI code, which can return the wrong world (e.g.
	//! a transient PIE world or null during shutdown). Returns nullptr if the subsystem isn't initialized.
	RUNTIMETOOLSSYSTEM_API
	UWorld* GetToolsWorld();


	/*
	 * Global Events
	 */
	RUNTIMETOOLSSYSTEM_API
	void RegisterEndOfFrameSceneAction(TFunction<void(void)>&& Func);

	RUNTIMETOOLSSYSTEM_API
	bool IsAppShuttingDown();


	/*
	 * Debug / Render Info panel extension
	 *
	 * The framework owns the read-only "Debug > Render Info" panel. Higher layers (the app, or
	 * plugins that can see things the framework can't — e.g. the ggml backend in GSMLToolkit)
	 * contribute extra lines by registering a provider, rather than the framework depending on
	 * them. Each provider appends zero or more lines when the panel is drawn (i.e. menu open).
	 */
	using FRenderInfoProvider = TFunction<void(TArray<FString>& /*OutLines*/)>;

	//! Register a render-info provider. Returns a non-zero handle for UnregisterRenderInfoProvider
	//! (returns 0 and registers nothing if Provider is unset).
	RUNTIMETOOLSSYSTEM_API
	int32 RegisterRenderInfoProvider(FRenderInfoProvider Provider);

	//! Remove a previously-registered provider. Safe to call with 0 or a stale handle.
	RUNTIMETOOLSSYSTEM_API
	void UnregisterRenderInfoProvider(int32 ProviderHandle);

	//! Invoke every registered provider in registration order, accumulating their lines.
	RUNTIMETOOLSSYSTEM_API
	void GatherRenderInfoLines(TArray<FString>& OutLines);
}