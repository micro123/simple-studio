"""Pure ledger rules. Only committed records participate in totals."""


def validated(category, amount):
    category = category.strip()
    if not category or len(category) > 48 or any(c in category for c in "\n\r\t,"):
        raise ValueError("请输入有效分类")
    if not amount.strip().removeprefix("-").isdecimal() or len(amount.strip()) > 9:
        raise ValueError("金额需要整数，最多 9 个字符")
    return category, int(amount)


def totals(records):
    income = sum(max(a, 0) for _, _, a in records)
    expense = sum(max(-a, 0) for _, _, a in records)
    return income, expense


def restore(draft, mode, key, records):
    if type(draft) is not str or mode not in ("", "edit"):
        raise ValueError("草稿类型或窗口不兼容")
    if key is not None and type(key) is not str:
        raise ValueError("记录主键类型不兼容")
    return totals(records)
