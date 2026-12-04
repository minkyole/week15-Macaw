# 타깃설정과 랙돌

- 하이더 우클릭: 1.6m 이내 상대의 등 뒤에서 타깃설정. 시야가 막히면 부착하지 않는다.
- 메롱 데칼은 척추를 따라가며, 부착 후 10초부터 활성화된다. 라운드 종료 후 다음 라운드 시작 시 제거된다.
- 군중 AI는 매 Tick `Shared.Game.TryNpcAttack(Entry)`를 호출한다. 반환값이 있으면 그 프레임 이동을 멈추고 `Entry.OnAttack`에서 공격 동작을 재생한다.
- 일반 NPC만 1.8m 안의 활성 타깃을 공격한다. 공격 쿨다운 6초, 타깃 기상 후 보호 2초로 연속 기절을 막는다.
- NPC 공격과 하이더 좌클릭 모두 5초 실제 랙돌 후 기상한다. NPC를 좌클릭으로 때리면 기존처럼 헌터 공격 쿨다운을 쓰지 않는다.
- 캡슐 충돌은 랙돌 동안 끄고 기상 시 이전 모드로 복원한다. P 재시작도 데칼·시설 점유·랙돌을 정리한다.
- 설정은 `GameMode.lua`의 `TargetRange`, `TargetArmTime`, `NpcAttackRange`, `NpcAttackCooldown`, `RagdollTime`, `RagdollRecoverGrace`에서 조절한다.

검증: Windows에서 `python CrowdGame/Tests/run_tests.py`를 실행한다. LuaJIT DLL은 엔진의 vcpkg 설치를 사용한다.

이미지: built-in image_gen으로 생성한 투명 배경 PNG를 `Content/Textures/TargetTaunt.png`와 `Content/UI/TargetTaunt.png`에 저장했다.
생성 프롬프트: 귀여운 메롱 얼굴, 따뜻한 노랑 원형 얼굴, 윙크, 분홍 볼과 작은 혀, 굵은 윤곽선, 멀리서도 읽히는 스티커 스타일, 정면 중앙 배치, 실제 투명 배경, 글자·워터마크 없음.

## Image generation prompt

Built-in image_gen, transparent_background=true.

Use case: stylized-concept. Asset type: game decal texture placed on the back of a character, also usable as an ability icon. Create one cute playful tongue-out face (Korean '메롱'): round warm yellow face, one eye winking, one happy eye, soft pink cheeks, small pink tongue sticking out. Bold clean dark outline, charming sticker-like cartoon, readable from a distance, flat colors, centered front view, square composition with generous transparent padding. Truly transparent background outside the face; no text, no letters, no watermark, no scenery, no mockup, no cast shadow.