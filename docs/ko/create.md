---
title: 만들기
description: Ampify용 테마, 스니펫, 확장 기능을 만들고, Apple Music에서 바로 확인하고, 카탈로그에 공유하기.
---

# Ampify용으로 만들기

테마는 텍스트 파일 몇 개가 든 폴더입니다. 확장 기능은 JavaScript 또는 TypeScript 파일과 매니페스트입니다. Ampify,
Apple Music, 터미널만 있으면 됩니다. 컴파일할 것도, 만들 계정도 없습니다. 자세한 문서는 영어로 되어 있습니다.

1. **작동하는 것에서 시작하세요.**
   `ampify new theme my-theme`(또는 `extension`, `snippet`, `app`)은 현재 폴더에 기본 틀을 만듭니다. 바로
   작동합니다.

2. **바로 확인하세요.**
   `ampify dev my-theme`은 이를 켜고 저장할 때마다 다시 불러옵니다. Apple Music을 다시 시작할 필요가 없습니다.

3. **꾸밀 곳을 찾으세요.**
   Apple Music의 각 영역에는 `.sidebar`, `.playbar`, `.track-row` 같은 고정된 이름이 있습니다
   ([전체 목록](../themes/names.md)). 나머지는 `ampify devtools`를 실행한 뒤 `ampify inspect`를 쓰세요.

4. **모양을 잡으세요.**
   색은 `colors.ini`에, 나머지는 `user.css`에 씁니다. 테마에 자체 설정을 둘 수도 있습니다.
   [테마 형식](../themes/format.md)을 참고하세요.

5. **또는 기능을 더하세요.**
   확장 기능은 `Ampify` API를 사용합니다. 플레이어, 메뉴, 패널, 저장소 등입니다. 권한은 설치 전에 표시됩니다.
   [확장 기능 안내서](../extensions/guide.md)와 [API](../extensions/api.md)를 참고하세요.

6. **검사하세요.**
   `ampify validate my-theme`은 카탈로그와 같은 규칙을 적용합니다.

7. **공유하세요.**
   `ampify publish my-theme`은 [공개 카탈로그](https://github.com/Shirowwww/ampify-catalog)에 pull request를 대신
   열어 줍니다. 병합되면 Marketplace와 [갤러리](themes.html)에 나타납니다.
   [다섯 단계](../extensions/catalog.md#propose-an-element-in-five-steps)를 참고하세요.
{: .steps}

## 한 가지 일에는 한 가지 방법

테마, 스니펫, 확장 기능은 같은 도구를 씁니다.

| 하려는 일 | 사용할 것 |
|---|---|
| 설정 제공하기 | 매니페스트의 [`settings`](../extensions/manifest.md#settings) |
| 이름, 설명, 설정 번역하기 | 매니페스트의 `translations` |
| 재생 막대 위치 따르기 | `@setting bar-position` |
| 재생 중인 앨범 표지의 색 쓰기 | CSS는 `--art-1`~`--art-3`, JavaScript는 `Ampify.color.playing()` |
| 화면 만들기 | `Ampify.ui`의 [노드](../extensions/api-interface.md#nodes) 또는 `Ampify.React` |

[테마가 스니펫과 확장 기능에 전달하는 것](../themes/layouts.md#what-snippets-and-extensions-read)도 있습니다.

## Spicetify에서 오셨다면

Spicetify의 `color.ini`는 그대로 작동합니다. `user.css`는 Spotify의 클래스 대신 Ampify의 이름을 써야 합니다.
[가져올 수 있는 것](../themes/spicetify.md)을 참고하세요.

## 라이선스

Ampify는 PolyForm Noncommercial License 1.0.0을 따릅니다. 상업적 이용을 제외하면 자유롭게 쓸 수 있고, 저작자 표시는
남겨야 합니다.

Ampify의 문서화된 형식과 API로 만든 것은 여러분의 것이며, 상업적이든 아니든 원하는 라이선스를 고를 수 있습니다.
`ampify new`의 기본 틀과 예제는 MIT 라이선스입니다.

## 더 알아보기

- [5분 만에 테마 만들기](../themes/guide.md)
- [테마 형식](../themes/format.md), [속성](../themes/properties.md), [효과](../themes/effects.md),
  [레이아웃](../themes/layouts.md)
- [확장 기능 작성하기](../extensions/guide.md)와 [매니페스트](../extensions/manifest.md)
- [명령줄](../cli.md)
