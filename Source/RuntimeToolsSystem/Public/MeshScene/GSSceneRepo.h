#pragma once


namespace GS
{

class SceneStorage;

class SceneRepo
{
public:
	SceneRepo();
	~SceneRepo();

	FString GetFilePath() const;

	bool SetActiveStorageFile(FString FilePath);
	void CloseActiveStorageFile();

	bool CommitSceneState();
	bool RestoreSceneState();


protected:
	TPimplPtr<SceneStorage> Storage;

};


}