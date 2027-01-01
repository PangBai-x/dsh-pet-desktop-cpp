# -*- coding: utf-8 -*-
"""交付证据纪律的机器校验（2026-09-22 起；2027-01-02 从旧版 pytest 移植入仓，纯标准库）。

`AGENTS.md` 的 Delivery evidence discipline 要求每份 PR 报告交付三份证据：
修改文件说明 / 性能分析 / 实机运行记录。本脚本把「规范本身还在」与「新报告是否
真的写了」都变成检查项——否则规范会随着文档编辑被静默删掉，而这正是它想防止的
失败模式。

检查项（任一不过 → 退出码 1，逐条列出）：
  1. 模板 docs/PR-REPORT-TEMPLATE.md 存在，且标题里逐字含三个必备章节名；
  2. 模板自身登记在 docs/INDEX.md（新文档入场规则第 1 条）；
  3. AGENTS.md 仍写明三个必备章节并指向模板（删规范 = 红）；
  4. 文件名日期 >= 2026-09-22 的 docs/PR-REPORT-*.md 至少有一份；
  5. 这批报告逐份在标题里含三个必备章节（标题级，不是正文里提一句）；
  6. 这批报告逐份登记在 docs/INDEX.md。
历史报告（2026-09-22 之前）一律豁免——回填旧报告不是本纪律的目的。

旧版实现在 tests/test_pr_report_discipline.py（pytest），已随旧版 Python 代码移出本仓
（R87）；规则与断言文案照搬，只把 pytest 的参数化改成了循环。

用法（任意目录均可跑）：
    python scripts/check_pr_reports.py
"""
import os
import re
import sys
from datetime import date

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = os.path.join(ROOT, 'docs')
TEMPLATE_NAME = 'PR-REPORT-TEMPLATE.md'
TEMPLATE = os.path.join(DOCS, TEMPLATE_NAME)
INDEX = os.path.join(DOCS, 'INDEX.md')
AGENTS = os.path.join(ROOT, 'AGENTS.md')

# 纪律生效日：文件名日期 >= 此日期的报告必须满足三份证据要求。
EVIDENCE_CUTOFF = date(2026, 9, 22)
# 三个必备章节（报告标题里必须逐字出现）。
REQUIRED_SECTIONS = ('修改文件说明', '性能分析', '实机运行记录')

DATE_RE = re.compile(r'-(\d{4})-(\d{2})-(\d{2})\.md$')


def read(path):
    with open(path, encoding='utf-8') as f:
        return f.read()


def report_date(name):
    """从文件名取报告日期；模板等无日期文件返回 None（不进纪律范围）。"""
    match = DATE_RE.search(name)
    if match is None:
        return None
    try:
        return date(*(int(part) for part in match.groups()))
    except ValueError:  # 文件名里的日期不合法：当成"没有日期"，由命名约定负责
        return None


def headings(text):
    """取 Markdown 标题文本（去掉 # 与首尾空白），用于标题级匹配。"""
    return [line.lstrip('#').strip() for line in text.splitlines() if line.lstrip().startswith('#')]


def missing_sections(text):
    return [s for s in REQUIRED_SECTIONS if not any(s in h for h in headings(text))]


def governed_reports():
    if not os.path.isdir(DOCS):
        return []
    return sorted(
        name for name in os.listdir(DOCS)
        if name.startswith('PR-REPORT-') and name.endswith('.md')
        and (d := report_date(name)) is not None and d >= EVIDENCE_CUTOFF
    )


def main():
    problems = []
    index_text = read(INDEX) if os.path.isfile(INDEX) else ''
    index_note = '' if index_text else '（docs/INDEX.md 本身读不到）'

    # 1. 模板必须存在且逐字含三个必备章节——它是提交者的复制源。
    if not os.path.isfile(TEMPLATE):
        problems.append('交付证据模板缺失：%s' % TEMPLATE)
    else:
        for section in REQUIRED_SECTIONS:
            if not any(section in h for h in headings(read(TEMPLATE))):
                problems.append('模板 %s 的标题里缺少必备章节「%s」' % (TEMPLATE_NAME, section))
        # 2. 模板是 docs/ 下的文档，按新文档入场规则必须登记。
        if TEMPLATE_NAME not in index_text:
            problems.append('%s 未在 docs/INDEX.md 登记（新文档入场规则第 1 条）%s' % (TEMPLATE_NAME, index_note))

    # 3. 规范必须写在 AGENTS.md 里并指向模板——纪律只写在 PR 描述或聊天里等于不存在。
    if not os.path.isfile(AGENTS):
        problems.append('AGENTS.md 缺失，交付证据规范无处安放')
    else:
        agents_text = read(AGENTS)
        for section in REQUIRED_SECTIONS:
            if section not in agents_text:
                problems.append('AGENTS.md 不再写明必备证据「%s」' % section)
        if TEMPLATE_NAME not in agents_text:
            problems.append('AGENTS.md 没有指向模板 %s' % TEMPLATE_NAME)

    # 4. 生效日之后至少应有一份报告；这条红了通常意味着首份范例被删或被改名成无日期格式，
    #    先确认命名约定仍被遵守，而不是直接删检查项。
    reports = governed_reports()
    if not reports:
        problems.append('没有找到日期 >= %s 的 docs/PR-REPORT-*.md；日期必须写在文件名末尾'
                        '（-YYYY-MM-DD.md）才能进入纪律范围' % EVIDENCE_CUTOFF)

    # 5 / 6. 生效日之后的报告必须逐字含三个必备章节，并在 docs/INDEX.md「PR 报告存档」登记。
    for name in reports:
        missing = missing_sections(read(os.path.join(DOCS, name)))
        if missing:
            problems.append('%s 缺少必备章节：%s；按 %s 补齐（判定标准见模板头的表）'
                            % (name, '、'.join(missing), TEMPLATE_NAME))
        if name not in index_text:
            problems.append('%s 未在 docs/INDEX.md 登记（新文档入场规则第 1 条）%s' % (name, index_note))

    if problems:
        for item in problems:
            print('FAIL  ' + item)
        print('[check-pr-reports] 未通过：%d 处问题' % len(problems))
        return 1
    print('[check-pr-reports] 通过：模板 / AGENTS 规范 / %d 份生效日后的报告（三个必备章节 + INDEX 登记）' % len(reports))
    return 0


if __name__ == '__main__':
    sys.stdout.reconfigure(errors='replace')  # 控制台编码放不下某个字符时用 ? 代替，不因打印崩溃
    sys.exit(main())
