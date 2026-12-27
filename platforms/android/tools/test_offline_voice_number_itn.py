#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Test the APK rule with the same TextNormalizer used by sherpa-onnx."""

import unittest
from pathlib import Path

from kaldifst import TextNormalizer

RULE = Path(__file__).resolve().parents[1] / "app/src/main/assets/offline-voice/number-itn.fst"


class OfflineVoiceNumberItnTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.normalizer = TextNormalizer(str(RULE))

    def test_numbers(self):
        cases = (
            ("二百五十", "250"),
            ("两百五十元。", "250元。"),
            ("这东西二百五块。", "这东西250块。"),
            ("一千零五", "1005"),
            ("三千五块", "3500块"),
            ("十万两千三百四十五", "102345"),
            ("一亿两千三百四十五万六千七百八十九", "123456789"),
            ("负二百五十", "-250"),
            ("零点五公斤", "0.5公斤"),
            ("二点五米", "2.5米"),
            ("二百五十.", "250."),
            ("他是个二百五，报价是二百五十元。", "他是个二百五，报价是250元。"),
        )
        for text, expected in cases:
            with self.subTest(text=text):
                self.assertEqual(expected, self.normalizer.normalize(text))
                self.assertEqual(expected, self.normalizer.normalize(expected))

    def test_spoken_digit_sequences(self):
        for text, expected in (
            ("你给幺零零八六打个电话", "你给10086打个电话"),
            ("一零零八六", "10086"),
            ("一零零八六。", "10086。"),
            ("一〇〇八六", "10086"),
            ("一00八六", "10086"),
            ("号码一零零八六", "号码10086"),
            ("零一零一二三四五六七八", "01012345678"),
            ("幺〇〇八六", "10086"),
            ("拨打幺0086。", "拨打10086。"),
            ("幺幺零、幺二零、幺幺九", "110、120、119"),
            ("联系幺三八零零幺二三四五六", "联系13800123456"),
            ("号码零幺〇，金额二百五十元", "号码010，金额250元"),
        ):
            with self.subTest(text=text):
                self.assertEqual(expected, self.normalizer.normalize(text))
                self.assertEqual(expected, self.normalizer.normalize(expected))

    def test_contextual_formats(self):
        for text, expected in (
            ("你给一零零八六打个电话", "你给10086打个电话"),
            ("拨打一零零八六", "拨打10086"),
            ("验证码：零二六八", "验证码：0268"),
            ("手机号是一三八零零一二三四五六", "手机号是13800123456"),
            ("二零二六年十二月二十二日", "2026年12月22日"),
            ("二零二六年五月一号", "2026年5月1号"),
            ("二〇二六年", "2026年"),
            ("二零二六年五月", "2026年5月"),
            ("五月一日", "5月1日"),
            ("上午九点半", "上午9点半"),
            ("下午两点三分", "下午2点03分"),
            ("今天九点零五分", "今天9点05分"),
            ("北京时间九点零五分", "北京时间9点05分"),
            ("下午两点三分五秒", "下午2点03分05秒"),
            ("晚上十点15分", "晚上10点15分"),
            ("合格率百分之九十七点五", "合格率97.5%"),
            ("同比负百分之十二点五", "同比-12.5%"),
            ("百分之3.5", "3.5%"),
            ("百分之百", "100%"),
            ("总量的千分之二", "总量的2‰"),
            ("价格三元五角二分", "价格3元5角2分"),
        ):
            with self.subTest(text=text):
                self.assertEqual(expected, self.normalizer.normalize(text))
                self.assertEqual(expected, self.normalizer.normalize(expected))

    def test_explicit_quantities(self):
        for text, expected in (
            ("如果这个数字是二五零，那么下一个数字可能是1638",
             "如果这个数字是250，那么下一个数字可能是1638"),
            ("如果这个数字是二百五，那么下一个数值可能是258",
             "如果这个数字是250，那么下一个数值可能是258"),
            ("下一个数字可能是一六三八", "下一个数字可能是1638"),
            ("数值：二百五十八", "数值：258"),
            ("读数为负两点三", "读数为-2.3"),
            ("数量是五", "数量是5"),
            ("他说是个二百五，金额是二百五", "他说是个二百五，金额是250"),
        ):
            with self.subTest(text=text):
                self.assertEqual(expected, self.normalizer.normalize(text))
                self.assertEqual(expected, self.normalizer.normalize(expected))

    def test_alphanumeric_codes(self):
        for text, expected in (
            ("T 九 S 三", "T9S3"),
            ("t九s三", "t9s3"),
            ("机型 T 九 S 三，", "机型 T9S3，"),
            ("T9 S三", "T9S3"),
            ("T 9 S 3", "T9S3"),
            ("T 九S 三", "T9S3"),
            ("A 一 B 二 C 三", "A1B2C3"),
            ("T 九零 S 三四", "T90S34"),
            ("型号 X 幺 Y 〇", "型号 X1Y0"),
            ("T九S三 A四B二", "T9S3 A4B2"),
            ("T 三联网卡", "T3联网卡"),
            ("t三联网卡", "t3联网卡"),
            ("T 三 联网卡WiFi断了", "T3联网卡WiFi断了"),
            ("T 3 联网卡", "T3联网卡"),
            ("我用的是 A 二网卡", "我用的是 A2网卡"),
            ("T 九 S 三联网卡", "T9S3联网卡"),
            ("选择A一会儿再说", "选择A一会儿再说"),
            ("切到 B 三秒后再说", "切到 B 三秒后再说"),
            ("press T 九 and S 三", "press T 九 and S 三"),
        ):
            with self.subTest(text=text):
                self.assertEqual(expected, self.normalizer.normalize(text))
                self.assertEqual(expected, self.normalizer.normalize(expected))

    def test_preserves_ambiguous_spans(self):
        for text in (
            "二百五",
            "他是个二百五。",
            "两百五",
            "幺幺",
            "幺蛾子",
            "十三幺",
            "七七八八",
            "一千五",
            "得分是两点三分",
            "比较五月花和夕阳",
            "一二三木头人",
            "一二三四五上山打老虎",
            "零七八碎",
            "周一二三打电话",
            "一二三四年级",
            "买了三块五花肉",
            "呃，我想了一下。",
            "十一点二十上课",
            "三心二意",
            "一五一十",
            "十分满意",
            "十足",
            "二百五百",
            "十七八岁",
            "收入是250元。",
            "Android 端离线输入。",
        ):
            with self.subTest(text=text):
                self.assertEqual(text, self.normalizer.normalize(text))


if __name__ == "__main__":
    unittest.main()
