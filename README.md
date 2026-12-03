![Uta](docs/screenshot.png)

# Uta · 歌

给 Omarchy 桌面做的日文歌逐句学习器：一边听，一边跟着歌词唱。不是背单词的卡片，也不是语法课——屏幕上只有两句词，像 KTV 一样，唱完一句，下一句顶上来。

## 它做什么

- **随身带了三首歌**：`はじめての歌`、`夜の歌`、`雨のあと`。歌词、振假名、中文意思都写在曲目文件里，打开就能唱，不用下载，也不用往 `~/Music` 放东西。
- **伴奏是代码合成的**：没有真实录音、没有版权问题。`src/song.cpp` 用 A 小调五声音阶给每个假名（mora）一个音符，每句下面垫一条和弦，前奏、尾声都有。歌词时间戳和音频长度来自同一张时间表，所以永远对得上。
- **两句一屏**：当前句大字（40px）带珊瑚色竖线，下面小字是下一句（26px），当前句再往下是中文意思。换句时整组轻轻上浮一下。
- **假名写在汉字上面**：`{漢字|かんじ}` 渲染成振假名，小字在上、汉字在下，基线和断行跟着走。
- **按 `E` 改读音、写意思**：内置曲目也能改，存在应用自己的状态目录里，曲目文件本身不动。
- **`L` 循环一句**：跟着这一句反复唱，适合跟读。
- **自己的歌也能放**：`~/Music`（或任意目录）里成对的 `.lrc` + `mp3/flac/m4a/ogg/opus/wav/aac` 照旧能用，排在内置曲目后面。
- **贴一个链接就能听**：`Ctrl L` 打开直链音频，音频旁边同名的 `.lrc` 会自动取来；也可以直接贴 `.lrc` 的地址。

## 界面

左边是曲目单，右边是舞台。配色照着 claude.ai：米白纸面 `#FAF9F5`、近黑墨 `#141413`、珊瑚强调 `#D97757`。标题和歌词用 Noto Serif CJK JP，界面用 Noto Sans CJK JP，时间码用 iA Writer Mono S。窗口四角跟随 Hyprland 的 `decoration:rounding`（Omarchy 默认是 0，所以是直角）；界面语言跟随 Omarchy 的 Language 设置，中英双语，改语言不用重启。

## 快捷键

| 键 | 作用 |
| --- | --- |
| `Space` | 播放 / 暂停；没有音频时读下一句 |
| `←` `→` | 上一句 / 下一句 |
| `↑` `↓` | 上一首 / 下一首 |
| `L` | 循环当前这句 |
| `E` | 给这一句写读音和意思 |
| `Ctrl L` | 打开一个在线链接 |
| `?` | 全部快捷键 |
| `Q` | 退出 |

## 在线链接

![链接](docs/link.png)

`Ctrl L`（或按 `?` 看快捷键）可以贴两种地址：

- **音频直链**：`https://host/path/song.mp3`。应用直接流播，同时自动尝试同目录的 `song.lrc`；取到了就用它的词和读音，没有就进入空词模式，按 `E` 自己写。
- **歌词直链**：`https://host/path/song.lrc`，只取词，不取音频。

只支持直链，不支持网页链接：YouTube、B 站、网易云这类**页面**地址需要额外的解析器，也牵涉平台条款和版权，应用里没有内置。想用这些歌，请您自己把音频取到本地，再拖进窗口——本地文件和同名 `.lrc` 会自动配对。

链接播放的音频不落盘，链接本身也只留在这一轮会话里；重启后回到内置曲目。请只打开您有权使用的音频。

## 自带的歌

三首都是自创的短歌，7–8 句，约 30 秒，正好一次跟读完。想加自己的，照 `src/songs/*.json` 的结构写一份，把 id 加进 `src/song.cpp` 的 `kSongIds`，然后重新构建：

```json
{
  "title": "はじめての歌",
  "artist": "uta · 合成",
  "lines": [
    { "text": "{窓|まど}の{外|そと}は まだ{暗|くら}い", "gloss": "窗外的天，还黑着" }
  ]
}
```

`{漢字|かんじ}` 的读音也会被数成 mora，音符就跟着词走。

## 构建与安装

Omarchy 自带了要用的东西：`qmake6`、`make`、C++ 编译器、Qt 6 的 base / declarative / multimedia / wayland 模块。

```sh
bin/build          # qmake6 + make，产出 build/uta
bin/test           # 编译并离屏跑 Qt Test（歌词解析、合成器时间表、WAV 头、注音存取、主题圆角、语言回退）
bin/install        # makepkg -fsi：装进 /usr/bin 和启动器
bin/install-user  # 没有 root 时：解包到 ~/.local，同样出现在启动器里
```

装完按 `Super + Space` 搜 "Uta"（中文界面下是「歌」）。

合成出的 WAV 缓存在 `~/.cache/uta/audio/`，每个曲目一份，删掉也会自己重新生成。

## 一点实现说明

`src/song.cpp` 的 `Synth::schedule` 把每句的起点和长度算成采样数；`Synth::render` 按同一张表写 16-bit、单声道、44.1 kHz 的 WAV（音乐盒式包络 + 每句一条和弦 + 低八度贝斯）；歌词拿 `Synth::millisecondTimes` 的毫秒值。两边同一个来源，所以拖进度、循环、切歌都不会错位。

`src/annotations.cpp` 把读音写到 `~/.local/state/uta/annotations/`，按歌曲标识哈希成文件，写入是原子的（先写旁边再改名）。

## 许可

MIT。`src/theme.*`、`src/translator.*` 和 `bin/` 里的脚本起头自 Omacut 与 Monologue（MIT，David Heinemeier Hansson）；详见 LICENSE。
