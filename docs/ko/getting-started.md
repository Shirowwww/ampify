---
title: 시작하기
description: Ampify 설치, 테마 고르기, 원래의 Apple Music으로 돌아가기, 그리고 Apple Music 업데이트 후 Ampify가 꺼졌을 때 할 일.
---

# Ampify 시작하기

Ampify를 설치하고, 평소처럼 Apple Music을 연 다음, Marketplace에서 테마를 고르세요. 자세한 문서는 영어로 되어
있습니다.

Windows 10 또는 11(x64)과, Microsoft Store에서 설치해 로그인한 Apple Music이 필요합니다. Ampify는 Apple ID를 묻지
않으며 Apple Music의 파일을 바꾸지 않습니다.

## 설치

먼저 Apple Music을 닫으세요. 시계 옆 알림 영역에서도 종료해야 합니다. 그런 다음 두 가지 방법 중 하나를 고르세요.

**PowerShell로.** 시작 메뉴에서 열고, 다음 줄을 붙여 넣은 뒤 Enter 키를 누르세요.

```powershell
irm https://raw.githubusercontent.com/Shirowwww/ampify/main/scripts/install.ps1 | iex
```

최신 버전을 내려받아 확인한 뒤 설치 프로그램을 실행합니다.

**zip 파일로.**

1. [최신 릴리스](https://github.com/Shirowwww/ampify/releases/latest)에서 `ampify-<version>-windows-x64.zip`을
   내려받으세요.
2. 마우스 오른쪽 버튼을 누르고 **모두 압축 풀기**를 고르세요. zip 안에서는 설치가 되지 않습니다.
3. 새 폴더에서 `ampify_setup.exe`를 두 번 클릭하세요.

"Windows의 PC 보호"가 표시되면 **추가 정보**를 누른 다음 **실행**을 누르세요. Ampify에는 아직 코드 서명이 없습니다.
다른 메시지가 나오면 [문제 해결](../troubleshooting.md#windows-or-an-antivirus-blocks-ampify)을 참고하세요.

## Apple Music 열기

평소 쓰던 아이콘으로 열면 Ampify도 함께 로드됩니다. 다음이 생깁니다.

- 사이드바 맨 아래의 **Ampify**: Marketplace입니다.
- Apple Music 설정의 '고급'에 있는 **Ampify**: Ampify 설정입니다.
- 재생 막대 오른쪽의 **지금 재생 중** 버튼: 전체 화면 플레이어입니다(Esc로 닫습니다).

## 테마 고르기

설치한 직후의 Apple Music은 전과 똑같습니다. 바꾸려면 다음과 같이 하세요.

1. 사이드바에서 **Ampify**를 누르세요.
2. **테마**에서 마음에 드는 테마의 **설치**를 누르세요. 바로 적용됩니다.
3. Dark와 Light처럼 색상 구성표가 여러 개라면 테마의 메뉴에서 고르세요.

![Apple Music 안의 Marketplace](../assets/home/market.webp)

| 용어 | 뜻 |
|---|---|
| 테마 | Apple Music의 모양을 바꿉니다. 한 번에 하나만 씁니다 |
| 스니펫 | 어떤 테마 위에도 얹는 작은 모양 변경입니다 |
| 확장 기능 | 기능을 더합니다 |
| 앱 | 사이드바에 페이지를 더합니다 |

사용 중인 테마의 **끄기**를 누르면 Apple의 모양으로 돌아갑니다.

## 확장 기능 추가

Marketplace에서 설치합니다. 권한이 필요한 확장 기능은 동의하기 전에 권한을 보여 줍니다.

멈춘 곡을 다시 시작하는 **재생 지킴이**는 Ampify에 들어 있으며 처음부터 켜져 있습니다. **Dolby Atmos 곡 음량
맞추기**는 처음에는 꺼져 있고, 켜면 소리가 작은 Atmos 곡을 다른 곡만큼 키워 줍니다.

## 설정 바꾸기

Apple Music의 **설정 > Ampify**를 여세요. 바꾼 내용은 바로 적용되고, 검색창은 모든 탭을 찾습니다.

| 탭 | 내용 |
|---|---|
| 모양 | 테마와 그 설정, 강조 색, 재생 막대, 사이드바, 스니펫 |
| 동작 | Apple Music을 닫거나, 앨범을 누르거나, 알림이 올 때의 동작 |
| 전체 화면 | 전체 화면 플레이어와 가사 |
| 사운드 및 확장 기능 | 확장 기능별 스위치와 설정 |
| 고급 | 네트워크, 안정성, 업데이트, 도움말 |

재생 막대는 어떤 테마에서든 위나 아래에 둘 수 있습니다. **모양 > 재생 막대**에서 고르세요.

**모양**에서는 포인터를 올린 항목의 효과를 작은 창이 보여 줍니다. 클릭하면 적용되고, **실행 취소**로 이전 상태로 돌아갑니다.

![모양 탭: 테마 그림과 선택을 미리 보여 주는 작은 창](../assets/home/look.webp)

## 언어 선택

Ampify는 Windows의 언어를 따릅니다. 한국어, 영어, 프랑스어, 독일어, 스페인어, 포르투갈어, 러시아어, 일본어,
중국어 간체, 이탈리아어를 지원합니다. 언어를 고정하려면 터미널에서 다음을 실행한 뒤 Apple Music을 다시 시작하세요.

```
ampify config language ko
```

`en`, `fr`, `de`, `es`, `pt`, `ru`, `ja`, `zh`, `it`, `ko`를 쓸 수 있습니다. `ampify config language ""`은 다시
Windows를 따릅니다.

## Apple Music으로 돌아가기

- **테마만 끄기:** 사용 중인 테마의 **끄기**, 또는 목록 끝의 **Apple Music 기본 모양 사용**을 누르세요.
- **Ampify를 잠시 끄기:** 터미널에서 `ampify restore`를 실행하세요. `ampify apply`로 다시 켭니다.
- **제거하기:** Windows 설정의 **앱 > 설치된 앱**에서 "Ampify for Apple Music"을 **제거**하세요.

자세한 내용과 업데이트 안내는 [영어 페이지](../updates.md)에 있습니다.

## Ampify가 꺼졌을 때

Apple Music이 원래 모양으로 열리고 알림이 표시됩니다. 원인은 두 가지입니다.

| 알림 | 이유 | 할 일 |
|---|---|---|
| "Ampify가 이번 시작을 건너뛰었습니다" | Apple Music이 시작하다가 두 번 연속 저절로 닫혔습니다 | Apple Music을 닫았다가 다시 여세요 |
| "Ampify가 여기서 로드되지 않습니다" | Apple Music이 업데이트되어 플레이어가 바뀌었습니다 | 할 일은 없습니다. 다음 Ampify 업데이트에서 돌아옵니다 |

알림이 없었다면 `ampify apply`를 실행하고 Apple Music을 다시 시작하세요. 그 밖의 문제는
[문제 해결](../troubleshooting.md)을 참고하세요.
