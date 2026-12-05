# SDL3 게임패드 입력

엔진 C++ 입력 계층에 SDL3 게임패드를 추가했다. 키보드·마우스와 Win32 창은 기존 구현을 사용한다. Lua 바인딩과 CrowdGame의 로컬·네트워크 조작 및 안내 전환도 연결했다.

## 의존성과 빌드

- 기존 vcpkg manifest에 `sdl3`를 추가했다. 저장소 baseline에서 설치된 버전은 3.4.16이다.
- SDL 헤더는 Platform의 private 구현에서만 사용한다. Core의 공개 타입은 SDL에 의존하지 않는다.
- `premake5.lua`는 Platform과 데스크톱 실행 파일에 `SDL3` 링크를 연결한다. 전용 서버는 Platform/SDL 런타임을 사용하지 않는다.
- `StageGamepadRuntime.ps1`은 구성에 맞는 SDL3.dll과 라이선스를 실행 파일 옆에 복사한다. 파일을 팀원에게 전달할 때 이 출력 폴더를 함께 전달한다.

```powershell
.tools/vcpkg/vcpkg.exe install --triplet x64-windows
Scripts/premake5.exe vs2026
# 생성된 Macaw 솔루션을 Release 또는 Debug로 빌드한다.
```

## 프레임 처리와 수명

`FWindowsApplication::Create`에서 SDL 게임패드 서브시스템을 초기화한다. SDL Video를 사용하거나 Win32 창을 SDL 창으로 교체하지 않는다. 실패하면 경고를 남기고 키보드·마우스 입력은 계속 사용할 수 있다.

`PumpMessages`에서 FInput의 프레임 전이를 초기화하고 Win32 메시지를 처리한 뒤 SDL 이벤트와 패드 상태를 수집한다. 초기화·갱신·종료는 메인 스레드에서 호출한다. SDL 이벤트 큐는 현재 패드 백엔드가 소비한다. 이후 다른 SDL 이벤트 기능을 도입하면 이벤트 전달 경로도 함께 확장해야 한다.

최대 4개 패드가 서로 다른 슬롯을 사용한다. 연결 중인 다른 패드가 빠져도 나머지 슬롯은 재정렬하지 않는다. 재연결된 기기는 새 DeviceId를 받을 수 있으며 빈 슬롯을 사용한다. 이는 네트워크 플레이어/로컬 플레이어 번호 자동 배정 기능과 별개다.

## C++에서 읽기

```cpp
auto& Input = Application.GetInput();
const auto Pad = Input.GetGamepadState(0, Core::EInputRoute::Game);
if (Pad.Connected) {
    const FVector2 Move = Pad.LeftStick;
    const FVector2 Look = Pad.RightStick;
    const float Aim = Pad.LeftTrigger;
    const float Fire = Pad.RightTrigger;
    if (Input.WasGamepadButtonPressed(0, Core::EGamepadButton::South,
                                     Core::EInputRoute::Game)) {
        // 게임 코드에서 점프 등의 동작을 연결한다.
    }
}
```

- `South/East/West/North`는 위치 기준이다. South는 Xbox A, PlayStation Cross에 해당한다.
- `IsGamepadButtonDown`, `WasGamepadButtonPressed`, `WasGamepadButtonReleased`로 유지·누름·해제를 조회한다. 상태는 프레임별 polling 기준이며 한 프레임 사이에 끝난 매우 짧은 누름을 모두 기록하는 이벤트 스트림은 아니다.
- 스틱 범위는 [-1,1], 위쪽은 +Y다. 반경 0.15 데드존 이후 범위를 다시 환산하며 대각선 길이는 1 이하로 제한한다.
- 트리거 범위는 [0,1], 데드존은 0.05다.
- `GetGamepadCount`, `IsGamepadConnected`, `WasGamepadConnected`, `WasGamepadDisconnected`로 연결 상태를 확인한다.
- 상태에는 SDL instance ID에 대응하는 DeviceId, 이름, 제품군, USB Vendor/Product ID가 있다. 제품군은 표시용 힌트이며 모든 기기의 세부 기능을 보장하는 값은 아니다.
- 잘못된 슬롯/버튼은 빈 상태 또는 false를 반환한다. 전달된 축 값은 유한한 범위로 제한한다.

## 입력 차단

기본 조회 경로는 기존 키 API와 같은 Application이다. 게임 조작에서는 반드시 Game 경로를 지정한다. Game 경로는 기존 `SetGameInputEnabled`를 따른다.

창 포커스를 잃으면 버튼·축을 전달하지 않고 진동을 멈춘다. 포커스 복귀, 게임 입력 재활성화, 기기 연결 시 이미 누른 버튼은 해제 후 다시 눌러야 동작한다. 축은 두 스틱과 두 트리거가 모두 중립으로 돌아온 뒤 전달한다. 연결 정보는 입력 차단 중에도 조회할 수 있다.

```cpp
// 진동이 지원되지 않는 기기나 비활성 게임 입력에서는 false다.
Application.SetGamepadRumble(0, 0.3f, 0.6f, 200);
```

## 검증

Platform Release 빌드 후 다음 스크립트를 실행한다. 실제 기기에 입력이나 진동을 보내는 테스트 대신 SDL 가상 패드를 생성해 검사한다.

```powershell
Scripts/TestGamepadInput.ps1
```

검사 범위: 버튼 전이, 경로 전환 중 누른 입력 억제, 포커스 복귀 시 유령 입력 방지, 데드존·정규화·트리거, 4개 슬롯, 프레임 복사, 연결/해제, 가상 기기의 진동과 포커스 상실 시 정지, 반복 종료, 숨겨진 Win32 창 두 개의 입력 전달과 SDL 참조 수명. 총 64개 검사가 통과했다. 실제 Xbox/PS 기기의 USB·Bluetooth 연결 확인은 별도로 필요하다.

SDL 공식 자료: https://wiki.libsdl.org/SDL3/CategoryGamepad

## Lua 바인딩과 게임 연결

Lua `Input`에 연결 수·연결/해제 전이·상태·버튼 유지/누름/해제 API를 노출했다. 슬롯은 C++와 같이 0~3이며 생략하면 0이다. 버튼은 `GamepadButton.South`처럼 물리적 위치로 조회한다.

```lua
if Input.IsGamepadConnected(0) then
    local Pad = Input.GetGamepadState(0)
    -- Pad.Type: Xbox / PlayStation / Nintendo / Unknown
    local X, Y = Pad.LeftX, Pad.LeftY
    if Input.WasGamepadButtonPressed(GamepadButton.South, 0) then
        -- 점프 등
    end
end
```

상태에는 Connected, DeviceId, Name, Type, Vendor, Product, LeftX/LeftY, RightX/RightY, LeftTrigger/RightTrigger가 있다. 축과 버튼은 Game 입력 경로로 읽고, 연결 메타데이터는 비활성 상태에서도 표시할 수 있다. ListenServer의 다른 플레이어 소유 스크립트에는 기존 `CanReadInput`과 같은 소유권 제한을 적용한다. C++의 진동 요청은 이 Lua 입력 바인딩과 별도다.

CrowdGame은 첫 번째 연결 슬롯을 사용한다. 네트워크 C++ 컨트롤러와 Lua가 같은 기준을 사용하며, 패드를 빼면 키보드/마우스로 돌아간다. 안내는 마지막 입력 장치가 아니라 **패드 연결 여부**를 기준으로 바뀐다. 패드가 연결되어도 키보드/마우스를 함께 사용할 수 있다.

| 동작 | Xbox | PlayStation | 키보드/마우스 |
| --- | --- | --- | --- |
| 이동 / 시점 | 왼쪽 / 오른쪽 스틱 | 왼쪽 / 오른쪽 스틱 | WASD / 마우스 |
| 달리기(유지) | RB | R1 | Shift |
| 점프 | A | X(크로스) | Space |
| 시설·로비 상호작용 | B | O(동그라미) | E |
| 조준 / 하이더 타깃설정 | LT | L2 | 우클릭 |
| 사격 / 따귀 | RT | R2 | 좌클릭 |
| 변장 | X | 네모 | Q |
| 도발 / 용의자 표시 | Y | 세모 | T |
| 감정 표현 선택 | LB 유지 + 오른쪽 스틱, 놓아서 실행 | L1 유지 + 오른쪽 스틱, 놓아서 실행 | R 유지 + 마우스 |
| 점수판(유지) | VIEW/BACK | 터치패드 또는 BACK | Tab |
| 로컬 Lua 자유 시점 | RS 누름 유지 | R3 누름 유지 | Alt |
| 설정 항목 / 값 변경 | 방향키·왼쪽 스틱 | 방향키·왼쪽 스틱 | W/S·A/D |
| 설정 저장 후 닫기 | A 또는 B 또는 START | X 또는 O 또는 OPTIONS | Enter/E/Esc |

PS 안내의 네모·세모는 폰트에 없는 특수문자 대신 한글로 표시한다. 트리거는 0.5를 넘는 시점에 한 번 실행하며 계속 누른다고 사격을 반복하지 않는다. 로비는 메뉴를 여닫는 프레임을 소비해서 같은 버튼이 점프·공격으로 전달되지 않게 한다. 설정창에 들어갈 때 움직이던 스틱은 중립으로 돌아온 후 탐색한다. 패드 탐색 중 정지한 마우스 포인터가 선택을 덮어쓰지 않으며, 마우스를 움직이면 포인터 조작도 가능하다.

로컬 Lua 이동과 역할별 요청 외에 네트워크 클라이언트의 C++ 이동·점프·시점도 연결했다. 감정 표현 메뉴에서 오른쪽 스틱은 선택에 사용한다. 서버 판정과 네트워크 프로토콜은 기존 요청 경로를 사용한다.

### 추가 검사

```powershell
Scripts/TestGamepadLua.ps1
python CrowdGame/Tests/run_tests.py
```

실제 sol/LuaJIT 바인딩의 enum·메타데이터·축·전이·소유권·입력 차단·잘못된 슬롯을 검사한다. 게임 Lua 검사는 PS/Xbox/Nintendo 표시, 능력 배지, 트리거 단발, 아날로그 이동, 네트워크 액션 요청, 패드 해제 복귀, 로비 방향 반복·저장·입력 소비·마우스 혼용을 다룬다. 기존 점프·타깃 전투 검사도 함께 실행한다. 실제 패드 버튼과 화면의 최종 확인은 별도다.
