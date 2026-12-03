![Uta](docs/screenshot.png)

# Uta · 歌

给 Omarchy 桌面做的日文歌逐句学习器：一边听，一边跟着歌词走。不是背单词的卡片，也不是语法课——只有一首歌，一句一句地唱过去。

## 它做什么

- **歌词跟着音乐走**：读标准 `.lrc` 时间戳，当前一句用珊瑚色竖线标出，唱过的句子淡下去，没唱到的亮着。点任意一句就跳过去。
- **假名写在汉字上面**：歌词里用 `{漢字|かんじ}` 标注读音，就渲染成振假名（ruby），小字在上、汉字在下，基线和断行都跟着走。
- **一句的意思**：当前这句下面显示你自己写的中文意思；按 `E` 可以改读音、写意思，存在应用的自己的状态目录里，`.lrc` 和音频文件永远不动。
- **循环一句**：`L` 把当前这句锁住反复唱，适合跟读。
- **没有音频也能读**：只有歌词时进入跟读模式，空格往下翻，一句一句把读音过一遍。第一次打开、`~/Music` 还是空的时候，会给你一首内置的示例（曲、读音、中文都是编的）。

## 歌放哪儿

把成对的文件放进 `~/Music`（或任何目录，`uta <目录>` 启动即可）：

```text
~/Music/夜の歌.lrc
~/Music/夜の歌.mp3     # 同名的 mp3 / flac / m4a / ogg / opus / wav / aac
```

歌词是有时间戳的 LRC，读音可写可不写：

```text
[ti:夜の歌]
[ar:テスト]
[00:00.00]{夜|よる}の{歌|うた}が {静|しず}かに{流|なが}れる
[00:05.00]{街|まち}の{灯|あか}りが {水|みず}に{映|うつ}る
```

窗口也接拖放：把 `.lrc`、音频或整个目录拖进去就打开。

## 快捷键

| 键 | 作用 |
| --- | --- |
| `Space` | 播放 / 暂停；没有音频时读下一句 |
| `←` `→` | 上一句 / 下一句 |
| `↑` `↓` | 上一首 / 下一首 |
| `L` | 循环当前这句 |
| `E` | 给这一句写读音和意思 |
| `?` | 全部快捷键 |
| `Q` | 退出 |

## 构建与安装

Omarchy 自带了要用的东西：`qmake6`、`make`、C++ 编译器、Qt 6 的 base / declarative / multimedia / wayland 模块。

```sh
bin/build          # qmake6 + make，产出 build/uta
bin/test           # 编译并离屏跑 Qt Test（歌词解析、注音存取、主题圆角、语言回退）
bin/install        # makepkg -fsi：装进 /usr/bin 和启动器
bin/install-user  # 没有 root 时：解包到 ~/.local，同样出现在启动器里
```

装完按 `Super + Space` 搜 "Uta"（中文界面下是「歌」）。

## 一点设计说明

配色照着 Claude：米白纸面 `#FAF9F5`、近黑墨 `#141413`、珊瑚强调 `#D97757`，歌词用 Noto Serif CJK JP，界面用 Noto Sans CJK JP，时间戳用 iA Writer Mono S。窗口四角跟随 Hyprland 的 `decoration:rounding`（Omarchy 默认是 0，所以是直角）；界面语言跟随 Setup > Language，改语言不用重启，英文和中文都带。

`src/annotations.cpp` 把读音写到 `~/.local/state/uta/annotations/`，按歌词路径哈希成文件，写入是原子的（先写旁边再改名）。

## 许可

MIT。`src/theme.*`、`src/translator.*` 和 `bin/` 里的脚本起头自 Omacut 与 Monologue（MIT，David Heinemeier Hansson）；详见 LICENSE。
