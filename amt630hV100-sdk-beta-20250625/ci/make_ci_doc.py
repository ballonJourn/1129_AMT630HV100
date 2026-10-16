# -*- coding: utf-8 -*-
"""
make_ci_doc.py - generate the build-chain usage document as a real .docx

No third-party dependency (no python-docx): the .docx (an OOXML zip package)
is assembled here directly. Re-run this script whenever build_all.bat changes
so the document stays in sync.

Usage:
    python ci\\make_ci_doc.py
Output:
    ci\\AMT630HV100_自动化构建说明.docx
"""

import os
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, u"AMT630HV100_自动化构建说明.docx")


# --------------------------------------------------------------------------
# helpers
# --------------------------------------------------------------------------
def esc(s):
    return (s.replace(u"&", u"&amp;").replace(u"<", u"&lt;").replace(u">", u"&gt;"))


def run(text, bold=False, code=False):
    rpr = u""
    if bold:
        rpr += u"<w:b/>"
    if code:
        rpr += (u'<w:rFonts w:ascii="Consolas" w:hAnsi="Consolas" w:eastAsia="Consolas"/>'
                u'<w:sz w:val="18"/>')
    if rpr:
        rpr = u"<w:rPr>" + rpr + u"</w:rPr>"
    return u'<w:r>%s<w:t xml:space="preserve">%s</w:t></w:r>' % (rpr, esc(text))


def para(text, style=None, code=False, bullet=False, bold=False, space_after=None):
    ppr = u""
    inner = u""
    if style:
        inner += u'<w:pStyle w:val="%s"/>' % style
    if bullet:
        inner += u'<w:ind w:left="420" w:hanging="240"/>'
    if space_after is not None:
        inner += u'<w:spacing w:after="%d"/>' % space_after
    if inner:
        ppr = u"<w:pPr>" + inner + u"</w:pPr>"
    prefix = u"\u2022  " if bullet else u""
    return u"<w:p>%s%s</w:p>" % (ppr, run(prefix + text, bold=bold, code=code))


def code_block(lines):
    out = []
    for ln in lines:
        out.append(u'<w:p><w:pPr><w:pStyle w:val="Code"/></w:pPr>%s</w:p>'
                   % run(ln if ln else u" ", code=True))
    return u"".join(out)


def table(rows, widths=None):
    ncol = len(rows[0])
    if widths is None:
        widths = [int(9000 / ncol)] * ncol
    borders = (u'<w:tblBorders>'
               + u"".join(u'<w:%s w:val="single" w:sz="4" w:color="999999"/>' % s
                          for s in ("top", "left", "bottom", "right", "insideH", "insideV"))
               + u'</w:tblBorders>')
    xml = [u'<w:tbl><w:tblPr><w:tblW w:w="0" w:type="auto"/>%s</w:tblPr>' % borders]
    for ri, row in enumerate(rows):
        cells = []
        for ci, cell in enumerate(row):
            shd = u'<w:shd w:val="clear" w:fill="EEEEEE"/>' if ri == 0 else u""
            cells.append(u'<w:tc><w:tcPr><w:tcW w:w="%d" w:type="dxa"/>%s</w:tcPr>%s</w:tc>'
                         % (widths[ci], shd, para(cell, bold=(ri == 0), space_after=0)))
        xml.append(u"<w:tr>%s</w:tr>" % u"".join(cells))
    xml.append(u"</w:tbl>")
    xml.append(para(u"", space_after=0))
    return u"".join(xml)


# --------------------------------------------------------------------------
# document content
# --------------------------------------------------------------------------
B = []
H1 = lambda t: B.append(para(t, style="Heading1"))
H2 = lambda t: B.append(para(t, style="Heading2"))
P = lambda t: B.append(para(t))
BUL = lambda t: B.append(para(t, bullet=True))
CODE = lambda lines: B.append(code_block(lines))
TBL = lambda rows: B.append(table(rows))

H1(u"AMT630HV100 自动化构建使用说明")
P(u"本文档说明 ci\\build_all.bat 自动化构建脚本的用法、路径配置方法以及常见问题。"
  u"脚本位于 SDK 的 ci 目录下，用于在命令行下一键完成固件编译、打包与部署，"
  u"无需打开 IAR 图形界面。")

H1(u"1. 环境要求")
TBL([
    [u"项目", u"要求", u"说明"],
    [u"操作系统", u"Windows", u"脚本为 .bat，cmd.exe 执行"],
    [u"编译器", u"IAR Embedded Workbench for Arm 8.3x", u"需含 IarBuild.exe（命令行构建工具）"],
    [u"Python", u"Python 2.7 或 3.x", u"用于 ci\\make_update_bin.py 合成 update.bin"],
    [u"磁盘空间", u"约 1GB 空闲", u"编译中间文件 + 产物"],
])
P(u"注意：IAR 版本建议 8.3x。若安装了多个 IAR 版本，请用第 2 节的方式指定使用哪一个。")

H1(u"2. 路径配置（每台机器只需做一次）")
P(u"IAR 的安装位置、以及固件产物的存放目录在不同机器上并不相同，脚本按以下优先级自动确定：")
TBL([
    [u"优先级", u"来源", u"适用场景"],
    [u"1", u"环境变量 IAR_BUILD_EXE / HCN_DEPLOY_DIR", u"临时指定、CI 环境"],
    [u"2", u"ci\\build_local.bat（本机配置文件）", u"推荐：一次配置长期生效"],
    [u"3", u"自动扫描（注册表 + 磁盘常见路径）", u"默认，多数情况无需配置"],
    [u"4", u"内置默认值", u"兜底"],
])

H2(u"2.1 推荐方式：创建 ci\\build_local.bat")
P(u"在 ci 目录下新建 build_local.bat，内容如下（按实际路径修改），脚本启动时会自动加载：")
CODE([
    u'@echo off',
    u'set "IARB=D:\\software\\IAR8.31\\common\\bin\\IarBuild.exe"',
    u'set "DEPLOY_DIR=D:\\out\\jiqi-hmi-update"',
])
P(u"该文件是本机私有配置，不纳入版本管理；换机器时重新建一份即可。")

H2(u"2.2 临时方式：设置环境变量")
CODE([
    u'set IAR_BUILD_EXE=D:\\software\\IAR8.31\\common\\bin\\IarBuild.exe',
    u'set HCN_DEPLOY_DIR=D:\\out\\jiqi-hmi-update',
    u'ci\\build_all.bat all',
])

H2(u"2.3 自动扫描的范围")
P(u"未显式配置时，脚本会依次尝试：")
BUL(u"注册表卸载项中 \"IAR Embedded Workbench\" 的 InstallLocation")
BUL(u"各盘符（C~K）下的常见安装根目录，再匹配 Embedded Workbench* 或 IAR* 子目录：")
CODE([
    u'<盘>:\\Program Files\\IAR Systems',
    u'<盘>:\\Program Files (x86)\\IAR Systems',
    u'<盘>:\\IAR Systems    <盘>:\\IAR',
    u'<盘>:\\software        <盘>:\\Program Files',
])
P(u"命中条件是该目录下存在 common\\bin\\IarBuild.exe。")

H2(u"2.4 脚本启动时的提示")
P(u"每次运行都会先打印实际使用的路径，便于确认配置是否生效：")
CODE([
    u'[cfg] IarBuild : D:\\software\\IAR8.31\\common\\bin\\IarBuild.exe',
    u'[cfg] deploy   : <SDK>\\update\\soc',
])
P(u"若未找到 IarBuild.exe，脚本会给出已搜索的位置以及两种修复方式，然后退出（不会误编译）。")

H1(u"3. 命令行用法")
TBL([
    [u"命令", u"编译内容", u"说明"],
    [u"ci\\build_all.bat", u"主工程", u"默认：只编主工程（全量）"],
    [u"ci\\build_all.bat all", u"boot + 主工程", u"完整包构建（不含 awtk）"],
    [u"ci\\build_all.bat awtk", u"awtk + 主工程", u"改过 awtk 源码后用"],
    [u"ci\\build_all.bat all awtk", u"awtk + boot + 主工程", u"需要时显式带上 awtk"],
    [u"ci\\build_all.bat clean", u"清理", u"清理所有工程的中间文件"],
    [u"ci\\build_all.bat <模式> make", u"增量", u"追加 make 参数改为增量编译"],
])
P(u"关于 awtk：主工程链接的是预编译库 lib\\awtk\\awtk_rgb565.a，"
  u"因此默认不编译 awtk；只有修改了 awtk 源码才需要显式加 awtk 参数。"
  u"awtk 全量编译耗时较长，请避免在每次构建中都触发。")

H2(u"3.1 常用示例")
CODE([
    u'ci\\build_all.bat                  日常：只编主工程',
    u'ci\\build_all.bat all              出完整升级包（boot + 主工程）',
    u'ci\\build_all.bat all make         完整包，增量编译',
    u'ci\\build_all.bat awtk             改了 awtk 源码后',
])

H1(u"4. 编译产物")
TBL([
    [u"产物", u"路径（相对 amt630hv100-freertos）", u"说明"],
    [u"主程序", u"proj\\AWTK\\Exe\\amt630hv100.bin", u"应用固件"],
    [u"awtk 库", u"lib\\awtk\\awtk_rgb565.a 等", u"仅 awtk 模式下更新"],
    [u"一级引导", u"app\\hcn\\boot\\AMTLDR\\AMT630Hv100\\Exe\\AMTLDR.bin", u"SD 升级用"],
    [u"SPI 引导", u"app\\hcn\\boot\\AMTLDR\\SPILDR\\Exe\\spildr.bin", u"SPI Flash loader"],
    [u"二级引导", u"app\\hcn\\boot\\STEPLDR\\Debug\\Exe\\stepldr.bin", u"Debug 配置"],
    [u"升级包", u"<DEPLOY_DIR>\\update.bin", u"由 make_update_bin.py 合成"],
])
P(u"脚本会把 amt630hv100.bin、三个引导 bin 和 update.bin 一并复制到 DEPLOY_DIR"
  u"（默认为工程内 <SDK>\\update\\soc 目录，不存在时脚本会自动创建；"
  u"也可用 build_local.bat 或环境变量 HCN_DEPLOY_DIR 指定其他位置）。")

H1(u"5. 常见问题")
H2(u"5.1 提示 IarBuild.exe not found")
P(u"按第 2.1 或 2.2 节指定路径。若已装 IAR 但自动扫描没找到，"
  u"说明安装目录不在扫描范围内（例如装在非标准盘符或自定义目录），请手动指定。")

H2(u"5.2 产物不是二进制，而是很大的文本文件")
P(u"这是 IAR 工程配置中 OOCOutputFormat 被改成了非 binary 所致（会输出 S-record 文本）。"
  u"正确值为 3（binary）。在 IAR 中打开工程，Options → Output Converter 检查并改回。")

H2(u"5.3 编译日志里看不到 AMTLDR 的用途提示")
P(u"AMTLDR 工程通过工程配置区分用途（AMTLDR.bin / spildr.bin），源码中有 "
  u"#pragma message 打印用途。该提示需要 -log info 级别才会显示；"
  u"脚本默认使用 -log warnings。需要确认时手动执行：")
CODE([
    u'"D:\\software\\IAR8.31\\common\\bin\\IarBuild.exe" '
    u'app\\hcn\\boot\\AMTLDR\\AMTLDR.ewp -build AMT630Hv100 -log info',
])

H2(u"5.4 什么情况下必须重新编译 awtk")
BUL(u"修改了 lib\\awtk 下的源码")
BUL(u"更换了 awtk 版本或编译配置（如色深）")
BUL(u"lib\\awtk\\awtk_rgb565.a 被删除或损坏")
P(u"其余情况（只改应用代码、UI、驱动）都不需要重新编译 awtk。")

H2(u"5.5 update.bin 合成失败")
P(u"脚本调用 python 执行 ci\\make_update_bin.py。请确认 python 已加入 PATH，"
  u"以及 update\\soc\\bootanim.bin、app\\hcn\\ui\\HCN_DC001\\res\\rom.bin 存在。")

# --------------------------------------------------------------------------
# package
# --------------------------------------------------------------------------
CONTENT_TYPES = u"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
<Default Extension="xml" ContentType="application/xml"/>
<Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/>
<Override PartName="/word/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml"/>
<Override PartName="/docProps/core.xml" ContentType="application/vnd.openxmlformats-package.core-properties+xml"/>
</Types>"""

RELS = u"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/>
<Relationship Id="rId2" Type="http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties" Target="docProps/core.xml"/>
</Relationships>"""

DOC_RELS = u"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml"/>
</Relationships>"""

CORE = u"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<cp:coreProperties xmlns:cp="http://schemas.openxmlformats.org/package/2006/metadata/core-properties"
 xmlns:dc="http://purl.org/dc/elements/1.1/">
<dc:title>AMT630HV100 自动化构建使用说明</dc:title>
<dc:creator>ci</dc:creator>
</cp:coreProperties>"""

STYLES = u"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<w:styles xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
<w:docDefaults><w:rPrDefault><w:rPr>
<w:rFonts w:ascii="Microsoft YaHei" w:hAnsi="Microsoft YaHei" w:eastAsia="Microsoft YaHei"/>
<w:sz w:val="21"/></w:rPr></w:rPrDefault>
<w:pPrDefault><w:pPr><w:spacing w:after="120" w:line="300" w:lineRule="auto"/></w:pPr></w:pPrDefault>
</w:docDefaults>
<w:style w:type="paragraph" w:default="1" w:styleId="Normal"><w:name w:val="Normal"/></w:style>
<w:style w:type="paragraph" w:styleId="Heading1"><w:name w:val="heading 1"/>
<w:basedOn w:val="Normal"/><w:pPr><w:spacing w:before="360" w:after="160"/>
<w:outlineLvl w:val="0"/></w:pPr>
<w:rPr><w:b/><w:sz w:val="32"/><w:color w:val="1F3864"/></w:rPr></w:style>
<w:style w:type="paragraph" w:styleId="Heading2"><w:name w:val="heading 2"/>
<w:basedOn w:val="Normal"/><w:pPr><w:spacing w:before="240" w:after="120"/>
<w:outlineLvl w:val="1"/></w:pPr>
<w:rPr><w:b/><w:sz w:val="26"/><w:color w:val="2E5496"/></w:rPr></w:style>
<w:style w:type="paragraph" w:styleId="Code"><w:name w:val="Code"/>
<w:basedOn w:val="Normal"/><w:pPr><w:spacing w:after="0" w:line="240" w:lineRule="auto"/>
<w:ind w:left="240"/><w:shd w:val="clear" w:fill="F2F2F2"/></w:pPr>
<w:rPr><w:rFonts w:ascii="Consolas" w:hAnsi="Consolas" w:eastAsia="Consolas"/>
<w:sz w:val="18"/></w:rPr></w:style>
</w:styles>"""


def build():
    body = u"".join(B)
    sect = (u'<w:sectPr><w:pgSz w:w="11906" w:h="16838"/>'
            u'<w:pgMar w:top="1134" w:right="1134" w:bottom="1134" w:left="1134"/></w:sectPr>')
    doc = (u'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
           u'<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">'
           u'<w:body>' + body + sect + u'</w:body></w:document>')

    zf = zipfile.ZipFile(OUT, "w", zipfile.ZIP_DEFLATED)
    zf.writestr("[Content_Types].xml", CONTENT_TYPES)
    zf.writestr("_rels/.rels", RELS)
    zf.writestr("word/document.xml", doc)
    zf.writestr("word/_rels/document.xml.rels", DOC_RELS)
    zf.writestr("word/styles.xml", STYLES)
    zf.writestr("docProps/core.xml", CORE)
    zf.close()


if __name__ == "__main__":
    build()
    print("[OK] %s (%d bytes)" % (os.path.basename(OUT), os.path.getsize(OUT)))
