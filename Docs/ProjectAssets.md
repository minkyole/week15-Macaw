# Google Drive 에셋 버전 관리

`ProjectAssets.json`은 현재 Git 커밋이 사용하는 에셋의 프로젝트 상대 경로, 크기, SHA-256 및 Google Drive 파일 ID를 기록합니다. Drive에는 SHA-256을 이름으로 사용해 각 버전을 개별 파일로 저장합니다. 과거 Git 커밋을 복원하려면 그 커밋이 참조하는 Drive 파일도 계속 보관해야 합니다.

## 처음 한 번 설정

1. Python 3.11 이상과 [rclone](https://rclone.org/install/)을 설치합니다.
2. `rclone config`에서 `macaw-drive`라는 Google Drive remote를 만들고 팀 폴더에 접근할 수 있는 계정으로 인증합니다.
3. remote의 고급 설정에서 `root_folder_id`를 팀이 지정한 폴더의 ID로 설정합니다. 파일을 내려받기만 하는 계정은 읽기 전용 범위를 사용할 수 있습니다. Google Workspace의 공유 드라이브에 있는 폴더라면 해당 공유 드라이브도 선택합니다. [rclone 폴더 설정](https://rclone.org/drive/#root-folder-id)

## 에셋 복원

```powershell
git pull
python Scripts/ProjectAssets.py sync
```

과거 커밋을 체크아웃한 뒤에도 같은 `sync` 명령을 사용합니다. 이미 해시가 일치하는 로컬 에셋은 그대로 사용합니다. 이전에 설치한 버전에서 내용이 바뀌었다면 동기화가 멈추므로 편집본을 보관한 뒤 다시 실행합니다. 현재 목록에서 빠진 파일의 정리는 수동으로 합니다.

## 에셋 게시

처음 관리할 에셋은 Git에 추적되지 않는 `.masset` 파일이어야 하며, 해당 프로젝트 상대 경로에 대한 `.gitignore` 규칙이 필요합니다.

```powershell
python Scripts/ProjectAssets.py publish CrowdGame/Content/WesternDesertTown/Material/MI_Fire.masset
git add ProjectAssets.json
```

필요한 코드 변경과 새로 추가한 무시 규칙이 있으면 목록과 함께 커밋합니다. 기존 경로의 수정을 게시할 때도 같은 `publish` 명령을 사용합니다. 이 도구는 동시 편집 잠금을 제공하지 않으므로 같은 바이너리 에셋의 편집 순서는 팀에서 정합니다.
