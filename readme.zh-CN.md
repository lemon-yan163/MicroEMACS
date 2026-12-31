# MicroEmacs

这是 Dave Conroy 1985 年 12 月那个老版本的 microemacs/uemacs。改了一些东西，
让它能在现在的 Linux、Cygwin、MSYS2 和 Windows 控制台上编译运行。它还是一个
小型的全屏键盘编辑器，没有外部依赖。

[English](readme.md)

运行 `me [file]` 或 `em [file]` 启动。

## 编译

makefile 在 `src/` 里。在仓库根目录执行：

```sh
make -C src
```

也可以：

```sh
cd src
make
```

Linux 和 POSIX 终端下生成 `src/me`，原生 Windows 下通常生成 `src/me.exe`。
需要 GNU make 和 C89 编译器（默认 gcc）。不依赖 curses 或 termcap。

目前 makefile 和 `ed.h` 只认 Linux、Cygwin/MSYS2 和 Windows。其他系统要自己
移植。

## 安装

安装 `me`、`em` 和手册页：

```sh
sudo make -C src install
```

默认前缀是 `/usr/local`，所以程序装到 `/usr/local/bin/me` 和
`/usr/local/bin/em`，手册页装到 `/usr/local/share/man/man1/em.1`。要装到别处，
用 `PREFIX=/usr` 或其他前缀。目标目录里已有的 `em` 会被删掉再替换，即使它是
符号链接。

`make -C src uninstall` 删除已安装的文件。

没有 root 权限时，如果 `~/.local/bin` 在 `PATH` 里：

```sh
mkdir -p ~/.local/bin
install -m 755 src/me ~/.local/bin/me
ln -sf me ~/.local/bin/em
```

安装目标用的是 POSIX 的 `install` 和 `ln`；原生 Windows 下直接把 `me.exe`
复制到 `PATH` 里的某个目录。

命令参考会装成手册页。现在的 `src/em.1` 是繁体中文：

```sh
man em
```

或 `man me`。

## 截图

在 WSL 的 Ubuntu 20.4 上运行：
![WSL-Ubuntu20.4](images/WSL-Ubuntu20.4.png)

在 Windows 10 上运行：
![Windows10](images/me-win10.png)

## UTF-8 支持

文本按 UTF-8 保存。简体中文、繁体中文、日文、韩文等都能打开、编辑和显示。
东亚字符按两列显示，光标移动、删除、按字移动、搜索和 kill 缓冲区都以完整
字符为单位，不按字节。

文件按 UTF-8 处理。不做编码转换，也不会去掉 UTF-8 BOM。遇到非法 UTF-8 时按
单个 Latin-1 字节处理，不会卡住，也不会走出行尾。

文件名和路径也按 UTF-8 保存和显示，支持较长的中文路径，顶部文件栏也能正常
显示中文文件名。Windows 下文件名会先转成宽字符再打开，所以原生控制台版本可以
用 UTF-8 路径。

## 自动缩进

源文件会根据文件名自动选择缩进模式。默认缩进 4 列（`C-U 0 C-I` 改用真正的
Tab；`C-U n C-I` 在 n 大于 1 时改 Tab 宽度）：

- C 和花括号类语言（`.c`、`.h`、`.cc`、`.cpp`、`.java`、`.js`、`.jsx`、
  `.ts`、`.tsx`、`.go`、`.rs`、`.cs`、`.kt`、`.swift`、`.php`、`.css`、
  `.json`、`.r`、`.pl`、`.zig` 等）使用 uEmacs 的 C 规则：`Enter` 和 `C-J`
  复制当前行缩进；行尾是 `{`、未闭合的 `(`/`[`、续行运算符，或者类型/控制
  结构头以 `)` 结尾时，多缩一级；输入 `}`、`)` 或 `]` 时对齐到对应的开始
  行；在自动缩进的行上输入 `{`，会退回结构头所在的列；`else`、`case` 等分支
  对齐到所在块；缩进后输入 `#`，会移到第 0 列。
- Python（`.py`、`.pyw`、`.pyi` 等）复制当前缩进，并在行尾是 `:`、括号未
  闭合或以反斜杠续行时多缩一级。右括号对齐到对应的开始行；在 `else`、`elif`、
  `except`、`finally` 或 `case` 开头的行输入冒号时，这一行会退回一级。
- HTML 和 XML（`.html`、`.htm`、`.xml`、`.svg`、`.vue`、`.svelte` 等）在未
  闭合元素内多缩一级，void 元素和自闭合元素后不缩进，`</...>` 结束标签对齐到
  对应的开始元素。
- Shell 脚本（`.sh`、`.bash`、`.zsh`、`.bashrc` 等）在 `then`、`do`、`else`、
  `{`、`(` 和 `case` 模式后缩进，`;;` 后回到模式所在层级，`fi`、`done`、
  `esac` 和 `}` 对齐到对应的块。
- Ruby（`.rb`、`.rake`、`Rakefile` 等）和 Lua（`.lua`）按关键字块缩进，
  `end`/`until`/`else` 等行会退回到对应的块级别。
- YAML（`.yaml`、`.yml`）在 `:` 结尾的键和未闭合的流式集合后多缩一级。

缩进分析使用 `src/syntax.c` 中的词法/语法分析器：能识别行注释、块注释、
单双引号字符串、Python 三引号字符串、Lua 长注释和 HTML 注释，并跨行匹配
括号；注释和字符串里的关键字或括号不会误触发缩进，多行括号结束后会回到
正确层级。

终端支持时使用 bracketed paste 粘贴：粘贴进来的代码保持原有缩进，不会在
每个换行处再触发一次自动缩进。只按文件名判断模式。其他文件还是普通换行；
`C-J` 仍会复制缩进。

## 顶部文件栏

最上面一行是文件栏，格式是 `----FILE:name------`，右边用 `-` 填满。文件名前
的 `*` 表示有未保存的修改，`!` 表示磁盘上的文件变了。底部没有 mode line，
最后一行留给消息。

`C-C` 会提示输入行号并跳到那一行。Control-Z 没有绑定功能，编辑时和提示里都会
被忽略，所以不会挂起编辑器；在提示里 Control-C 也会被忽略。

在提示里按 ESC（或 C-G）取消，什么都不会改。

## 磁盘上的文件改动

打开的文件大约每秒检查两次。别的程序改了文件后，文件栏里会出现 `!`。如果这个
缓冲区正在显示，编辑器会问：

    File changed on disk. Load modified file? [y/n]?

回答 `y` 会用磁盘上的版本替换缓冲区，并丢掉这个缓冲区里未保存的修改。回答
`n` 或按 C-G 保留当前内容。不会自动重新加载；没显示出来的缓冲区等切过去时
再问。

## Windows

原生 MinGW 版本用 Windows 控制台后端（`src/ntterm.c`）。它通过宽字符控制台
API 读写，所以 UTF-8 文本（包括中日韩）、Unicode 键盘输入和 UTF-8 文件名都
能用。控制台大小变化会被发现，别的程序改了磁盘文件也能检测到。MinGW/MSYS2
下正常的 `make` 会生成 `me.exe`。

Cygwin/MSYS2 的 POSIX 终端环境也能用，走 ANSI 后端，上面的功能都有。

## 行号与滚动

左侧默认显示行号。宽度跟着缓冲区的行数变，`C-X L` 开关。

长行会在窗口里软换行，不再横向滚动。英文尽量在空格处断行，中文可以在字与字
之间断行；UTF-8 字符、宽字符和组合字符不会被拆开。收尾标点（如 `，。、！？`）
尽量不放在行首，开头标点（如 `（《「『`）尽量不留在行尾。

`C-V` 和 `M-V` 按屏幕上的行滚动，每次滚动窗口的三分之二。光标刚移出上边或
下边时只滚一行；跳得很远时，会把光标所在行移到窗口中间。终端大小变化会重新
绘制。

## 搜索

`C-S` 向前搜索，`C-R` 向后搜索，直接按 `Enter` 使用上次的查找内容。搜索按
完整 UTF-8 字符匹配，不分大小写；到文件末尾或开头后会绕回另一端，并在消息
行显示 `Search wrapped`。

## 按键

命令还是原来的 MicroEMACS 那套。比较明显的新东西是 `C-X L` 开关行号、
`C-C` 按行号跳转，以及忽略 `C-Z`。完整命令表看 `man em`（或 `man me`）。

## 历史

1985 年 12 月的原始 Usenet 帖子在 `1985-original/`，`changes.txt` 记的是早年
为在现代系统上编译所做的修改。

## 许可

MicroEMACS 最早由 Dave G. Conroy 在 1985 年编写。仓库许可见 `LICENSE`；
`src/` 下还有一份自己的 `LICENSE`。
