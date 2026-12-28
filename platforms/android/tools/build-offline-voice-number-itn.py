#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Compile the bundled Chinese ASR number rule with Pynini 2.1.7."""

import argparse
from pathlib import Path
from string import ascii_letters

import pynini
from pynini.lib import pynutil, utf8


def pad_to(number, width):
    digit = pynini.union(*"0123456789")
    padding = pynini.union(*(
        pynutil.insert("0" * (width - length)) + digit ** length
        for length in range(1, width + 1)
    ))
    return (number @ padding).optimize()


def bounded_number(number, minimum, maximum):
    values = pynini.union(*(str(n) for n in range(minimum, maximum + 1)))
    return (number @ values).optimize()


def build_rule():
    digit = pynini.string_map([
        (char, str(value)) for value, char in enumerate("一二三四五六七八九", 1)
    ] + [("两", "2")])
    zero = pynini.union("零", "〇")
    skip_zero = pynutil.delete(zero)
    write_zero = pynini.cross(zero, "0")

    # The unit must be present or separated by an explicit zero. A bare
    # last digit in 二百五 is ambiguous and must not be split into 200 + 5.
    two_digits = digit + pynutil.delete("十") + (digit | pynutil.insert("0"))
    tens = two_digits | (pynini.cross("十", "1") + (digit | pynutil.insert("0")))
    hundreds = digit + pynutil.delete("百") + (
        tens | skip_zero + pynutil.insert("0") + digit | pynutil.insert("00")
    )
    thousands = digit + pynutil.delete("千") + (
        hundreds | skip_zero.ques + pynutil.insert("0") + tens
        | skip_zero + pynutil.insert("00") + digit | pynutil.insert("000")
    )
    section_with_unit = tens | hundreds | thousands
    section = digit | section_with_unit

    ten_thousand = section + pynutil.delete("万") + (
        skip_zero.ques + pad_to(section_with_unit, 4)
        | skip_zero + pynutil.insert("000") + digit
        | pynutil.insert("0000")
    )
    hundred_million = section + pynutil.delete("亿") + (
        skip_zero.ques + pad_to(ten_thousand | section_with_unit, 8)
        | skip_zero + pynutil.insert("0000000") + digit
        | pynutil.insert("00000000")
    )
    # Lone 十 can be part of an ordinary word such as 十足.
    integer = (
        two_digits | pynini.cross("十", "1") + digit
        | hundreds | thousands | ten_thousand | hundred_million
    )
    decimal = (section | ten_thousand | hundred_million | write_zero) + (
        pynini.cross("点", ".") + (digit | write_zero).plus
    )
    sign = pynini.cross("负", "-").ques

    # 幺 and longer runs with zero signal digit-by-digit reading.
    arabic_digit = pynini.union(*"0123456789")
    written_digit = digit | write_zero | arabic_digit
    serial_digit = written_digit | pynini.cross("幺", "1")
    serial_chars = pynini.project(serial_digit, "input").star
    digit_sequence = pynini.closure(serial_digit, 3)
    serial_number = (
        ((serial_chars + "幺" + serial_chars) @ digit_sequence)
        | ((serial_chars + (zero | "0") + serial_chars) @ pynini.closure(serial_digit, 5))
    ).optimize()

    # Explicit labels and actions also disambiguate sequences without 幺.
    number_label = pynini.union(
        "拨打", "致电", "电话", "电话号码", "联系电话", "手机号", "验证码",
        "短信验证码", "订单号", "快递单号", "尾号",
    )
    number_intro = pynini.union("是", "为").ques + pynini.union(" ", "：", ":").star
    contact_number = (
        number_label + number_intro + digit_sequence
        | "给" + digit_sequence + pynini.union("打电话", "打个电话", "发短信")
    )

    # Treat the span of numeral characters as a unit so a failed match
    # cannot rewrite a shorter prefix or suffix.
    numeral_char = pynini.union(*"零〇一二两三四五六七八九幺十百千万亿点负0123456789－-")
    boundary = pynini.difference(utf8.VALID_UTF8_CHAR, numeral_char)
    left = boundary | "[BOS]"
    right = boundary | "[EOS]"
    sigma = utf8.VALID_UTF8_CHAR.star.optimize()

    # Require calendar markers to distinguish dates from names such as 五月花.
    small_number = digit | write_zero | tens | pynini.closure(arabic_digit, 1, 2)
    year = written_digit ** 4
    month = bounded_number(small_number, 1, 12) + "月"
    day = bounded_number(small_number, 1, 31) + pynini.union("日", "号")
    calendar_date = year + "年" + month + day.ques | month + day
    year_right = "年" + (pynini.difference(utf8.VALID_UTF8_CHAR, "级") | "[EOS]")
    calendar_year = pynini.cdrewrite(year, left, year_right, sigma)

    # 分 can mark a score. Require a time of day when minutes are present.
    hour = bounded_number(small_number, 0, 23)
    minute_or_second = bounded_number(
        small_number | pynutil.delete("0") + arabic_digit | skip_zero + digit, 0, 59
    )
    clock_digits = pad_to(minute_or_second, 2)
    time_intro = pynini.union(
        "昨天", "今天", "明天", "凌晨", "清晨", "早上", "上午", "中午", "下午",
        "傍晚", "晚上", "午夜", "北京时间",
    )
    clock_time = (
        time_intro + hour + "点" + clock_digits + "分" + (clock_digits + "秒").ques
        | hour + pynini.union("点半", "点整", "点钟")
    )

    written_count = section | ten_thousand | hundred_million | write_zero | arabic_digit.plus
    written_quantity = written_count + ((pynini.cross("点", ".") | ".") + written_digit.plus).ques
    proportion = sign + (
        pynutil.delete("百分之") + (written_quantity | pynini.cross("百", "100")) + pynutil.insert("%")
        | pynutil.delete("千分之") + written_quantity + pynutil.insert("‰")
    )
    cent = written_digit + "分"
    amount = written_count + "元" + (written_digit + "角" + cent.ques | cent)

    # A measurement unit or an explicit quantity label disambiguates 二百五.
    shorthand = (
        digit + pynutil.delete("百") + digit + pynutil.insert("0")
        | digit + pynutil.delete("千") + digit + pynutil.insert("00")
        | section + pynutil.delete("万") + digit + pynutil.insert("000")
        | section + pynutil.delete("亿") + digit + pynutil.insert("0000000")
    )
    measures = pynini.union(
        "元", "块", "美元", "港元", "日元", "欧元", "公斤", "千克", "斤", "克",
        "吨", "公里", "千米", "米", "厘米", "毫米",
    )
    short_numbers = pynini.cdrewrite(sign + shorthand, left, measures, sigma)

    value_label = pynini.union("数字", "数值", "数量", "数目", "金额", "数额", "读数", "取值")
    assignment = pynini.union("是", "为", "等于", "可能是", "可能为", "约为", "大约是", "：", ":")
    spaces = pynini.accep(" ").star
    explicit_value = (
        value_label + spaces + assignment + spaces + sign
        + (written_quantity | shorthand | serial_digit.plus)
    )
    formatted = contact_number | calendar_date | clock_time | proportion | amount | explicit_value
    whole_numbers = pynini.cdrewrite((sign + integer) | serial_number | formatted, left, right, sigma)
    # Decimal notation and spoken times overlap before 分、刻、秒 and 半.
    decimal_right = pynini.difference(boundary, pynini.union("分", "刻", "秒", "半", "整")) | "[EOS]"
    decimal_numbers = pynini.cdrewrite(sign + decimal, left, decimal_right, sigma)
    # At least two letter-digit groups distinguish a spoken code from ordinary prose.
    letter = pynini.union(*ascii_letters)
    code_boundary = pynini.difference(boundary, letter)
    code_left = code_boundary | "[BOS]"
    code_right = code_boundary | "[EOS]"
    gap = pynutil.delete(spaces)
    group = letter + gap + serial_digit.plus
    compact_codes = pynini.cdrewrite(group + group.plus, code_left, code_right, sigma)

    # Keep already-compact codes separated. For spoken groups, consume the full run.
    separator = pynini.closure(" ", 1)
    next_group = separator + pynini.project(group, "input")
    end_of_code = pynini.difference(code_boundary + sigma, next_group + sigma)
    spoken_right = (end_of_code + "[EOS]") | "[EOS]"
    spoken = group + (pynutil.delete(separator) + group).plus
    spoken_codes = pynini.cdrewrite(spoken, code_left, spoken_right, sigma)

    # A device name can disambiguate a single group, as in T 三联网卡.
    device_type = pynini.union("联网卡", "网卡", "上网卡", "路由器", "交换机")
    device_codes = pynini.cdrewrite(group + gap, code_left, device_type, sigma)

    return (
        calendar_year @ short_numbers @ whole_numbers @ decimal_numbers @ compact_codes @ spoken_codes
        @ device_codes
    ).optimize()


if __name__ == "__main__":
    default_path = Path(__file__).resolve().parents[1] / "app/src/main/assets/offline-voice/number-itn.fst"
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, nargs="?", default=default_path)
    output = parser.parse_args().output
    output.parent.mkdir(parents=True, exist_ok=True)
    build_rule().write(str(output))
