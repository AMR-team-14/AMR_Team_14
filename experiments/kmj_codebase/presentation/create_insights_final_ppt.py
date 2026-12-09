import os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from pptx import Presentation
from pptx.util import Inches, Pt
from pptx.dml.color import RGBColor
from pptx.enum.text import PP_ALIGN, MSO_ANCHOR
from pptx.enum.shapes import MSO_SHAPE

plt.rcParams["font.family"] = "Malgun Gothic"
plt.rcParams["axes.unicode_minus"] = False

OUT_DIR = r"C:\Users\minjae\.gemini\antigravity\brain\3cfae1a6-f0a9-4b94-b1bd-6db8838d8d89\scratch\ppt_verified_charts"
os.makedirs(OUT_DIR, exist_ok=True)
PPTX_PATH = r"c:\logistic_final_project\AMR14_인사이트_최종_v10.pptx"

# Palette
NAVY = RGBColor(15, 23, 42)
SLATE_DARK = RGBColor(30, 41, 59)
BG_LIGHT = RGBColor(248, 250, 252)
WHITE = RGBColor(255, 255, 255)
BORDER = RGBColor(203, 213, 225)
TEXT_MAIN = RGBColor(15, 23, 42)
TEXT_SUB = RGBColor(51, 65, 85)
TEXT_MUTE = RGBColor(100, 116, 139)

RED = RGBColor(220, 38, 38)
RED_BG = RGBColor(254, 242, 242)
BLUE = RGBColor(37, 99, 235)
BLUE_BG = RGBColor(239, 246, 255)
TEAL = RGBColor(13, 148, 136)
TEAL_BG = RGBColor(240, 253, 250)
PURPLE = RGBColor(124, 58, 237)
PURPLE_BG = RGBColor(245, 243, 255)
AMBER = RGBColor(217, 119, 6)
AMBER_BG = RGBColor(255, 251, 235)
CODE_BG = RGBColor(241, 245, 249)

FONT = "Malgun Gothic"


def make_formula_img(filename, latex_lines, figsize=(5.62, 0.50), fontsize=10.5):
    fig = plt.figure(figsize=figsize, dpi=300)
    fig.patch.set_facecolor("#F1F5F9")
    ax = fig.add_axes([0, 0, 1, 1])
    ax.set_facecolor("#F1F5F9")
    ax.axis("off")
    if isinstance(latex_lines, str):
        ax.text(0.5, 0.5, latex_lines, ha="center", va="center", fontsize=fontsize, color="#0F172A", math_fontfamily="stix")
    else:
        ys = np.linspace(0.72, 0.28, len(latex_lines))
        for y, line in zip(ys, latex_lines):
            ax.text(0.5, y, line, ha="center", va="center", fontsize=fontsize, color="#0F172A", math_fontfamily="stix")
    path = os.path.join(OUT_DIR, filename)
    plt.savefig(path, dpi=300, facecolor="#F1F5F9")
    plt.close(fig)
    return path


def make_delta_chart(filename, labels, values, title, ylabel="비용 변화 (%)", fmt="{:+.1f}%", bar_colors=None):
    fig, ax = plt.subplots(figsize=(5.7, 2.15), dpi=220)
    fig.patch.set_facecolor("#FFFFFF")
    ax.set_facecolor("#FFFFFF")
    x = np.arange(len(labels))
    if bar_colors is None:
        bar_colors = ["#0D9488" if v <= 0 else "#7C3AED" for v in values]
    bars = ax.bar(x, values, width=0.50, color=bar_colors, zorder=3)
    ax.axhline(0, color="#64748B", linewidth=0.9, zorder=2)
    ax.grid(axis="y", linestyle="--", alpha=0.38, zorder=1)
    ax.set_xticks(x)
    ax.set_xticklabels(labels, fontsize=8.5, fontweight="bold", color="#1E293B")
    ax.tick_params(axis="y", labelsize=8, colors="#475569")
    ax.set_title(title, fontsize=9.2, fontweight="bold", color="#0F172A", pad=8)
    ax.set_ylabel(ylabel, fontsize=7.8, color="#475569")
    for sp in ["top", "right"]:
        ax.spines[sp].set_visible(False)
    ax.spines["left"].set_color("#CBD5E1")
    ax.spines["bottom"].set_color("#CBD5E1")

    min_v = min(min(values), 0)
    max_v = max(max(values), 0)
    span = max(max_v - min_v, 1.0)
    ax.set_ylim(min_v - (0.28 * span if min_v < 0 else 0.05 * span), max_v + (0.26 * span if max_v > 0 else 0.16 * span))

    for bar, v in zip(bars, values):
        va = "top" if v < 0 else "bottom"
        offset = -0.04 * span if v < 0 else 0.04 * span
        ax.text(
            bar.get_x() + bar.get_width() / 2,
            v + offset,
            fmt.format(v),
            ha="center",
            va=va,
            fontsize=8.2,
            fontweight="bold",
            color="#0F766E" if v <= 0 else "#6D28D9",
        )
    plt.tight_layout()
    path = os.path.join(OUT_DIR, filename)
    plt.savefig(path, dpi=220)
    plt.close(fig)
    return path


def make_grouped_chart(filename, labels, before_vals, after_vals, b_label, a_label, title, ylabel="비용 (%)", val_fmt="{:.1f}%"):
    fig, ax = plt.subplots(figsize=(5.7, 2.15), dpi=220)
    fig.patch.set_facecolor("#FFFFFF")
    ax.set_facecolor("#FFFFFF")
    x = np.arange(len(labels))
    w = 0.34
    b1 = ax.bar(x - w / 2, before_vals, w, label=b_label, color="#94A3B8", zorder=3)
    b2 = ax.bar(x + w / 2, after_vals, w, label=a_label, color="#0D9488", zorder=3)
    ax.grid(axis="y", linestyle="--", alpha=0.38, zorder=1)
    ax.set_xticks(x)
    ax.set_xticklabels(labels, fontsize=8.5, fontweight="bold", color="#1E293B")
    ax.tick_params(axis="y", labelsize=8, colors="#475569")
    ax.set_title(title, fontsize=9.2, fontweight="bold", color="#0F172A", pad=16)
    ax.set_ylabel(ylabel, fontsize=7.8, color="#475569")
    ax.legend(fontsize=7.6, frameon=False, loc="upper center", bbox_to_anchor=(0.5, 1.13), ncol=2)
    for sp in ["top", "right"]:
        ax.spines[sp].set_visible(False)
    ax.spines["left"].set_color("#CBD5E1")
    ax.spines["bottom"].set_color("#CBD5E1")
    ymin = min(min(before_vals), min(after_vals), 0.0)
    ymax = max(max(before_vals), max(after_vals), 0.0)
    span = max(ymax - ymin, 1.0)
    ax.axhline(0, color="#64748B", linewidth=0.9, zorder=2)
    ax.set_ylim(ymin - (0.24 * span if ymin < 0 else 0.04 * span), ymax + 0.26 * span)
    for bar in b1:
        h = bar.get_height()
        va = "top" if h < 0 else "bottom"
        off = -0.03 * span if h < 0 else 0.02 * span
        ax.text(bar.get_x() + bar.get_width() / 2, h + off, val_fmt.format(h), ha="center", va=va, fontsize=7.5, fontweight="bold" if h < 0 else "normal", color="#0F766E" if h < 0 else "#64748B")
    for bar in b2:
        h = bar.get_height()
        va = "top" if h < 0 else "bottom"
        off = -0.03 * span if h < 0 else 0.02 * span
        ax.text(bar.get_x() + bar.get_width() / 2, h + off, val_fmt.format(h), ha="center", va=va, fontsize=7.5, fontweight="bold", color="#0F766E" if h <= 0 else "#6D28D9")
    plt.tight_layout()
    path = os.path.join(OUT_DIR, filename)
    plt.savefig(path, dpi=220)
    plt.close(fig)
    return path


def make_stacked_junc_chart(filename):
    fig, ax = plt.subplots(figsize=(5.7, 2.15), dpi=220)
    fig.patch.set_facecolor("#FFFFFF")
    ax.set_facecolor("#FFFFFF")
    cases = ["Case 1", "Case 2", "Case 3", "Case 4", "Case 5"]
    fixed_occ = [58.4, 84.9, 68.1, 86.3, 86.0]
    contention = [41.6, 15.1, 31.9, 13.7, 14.0]
    x = np.arange(len(cases))
    ax.bar(x, fixed_occ, width=0.48, label="고정 0.36분 통과 비중", color="#1E293B", zorder=3)
    ax.bar(x, contention, width=0.48, bottom=fixed_occ, label="동적 충돌 대기 비중", color="#0D9488", zorder=3)
    ax.set_xticks(x)
    ax.set_xticklabels(cases, fontsize=8.5, fontweight="bold", color="#1E293B")
    ax.set_ylim(0, 118)
    ax.tick_params(axis="y", labelsize=8, colors="#475569")
    ax.set_ylabel("교차로 비용 구성 (%)", fontsize=7.8, color="#475569")
    ax.set_title("교차로 비용 2분해 실측 (200~500시드 반사실 실험, %)", fontsize=9.2, fontweight="bold", color="#0F172A", pad=16)
    ax.legend(fontsize=7.6, frameon=False, loc="upper center", bbox_to_anchor=(0.5, 1.13), ncol=2)
    for sp in ["top", "right"]:
        ax.spines[sp].set_visible(False)
    ax.spines["left"].set_color("#CBD5E1")
    ax.spines["bottom"].set_color("#CBD5E1")
    for i, (f, c) in enumerate(zip(fixed_occ, contention)):
        ax.text(i, f / 2, f"{f:.1f}%", ha="center", va="center", fontsize=7.8, fontweight="bold", color="#FFFFFF")
        if c >= 13:
            ax.text(i, f + c / 2, f"{c:.1f}%", ha="center", va="center", fontsize=7.5, fontweight="bold", color="#FFFFFF")
    plt.tight_layout()
    path = os.path.join(OUT_DIR, filename)
    plt.savefig(path, dpi=220)
    plt.close(fig)
    return path


def add_rect(slide, left, top, width, height, fill_color, border_color=None, rounded=False, line_pt=1.0):
    stype = MSO_SHAPE.ROUNDED_RECTANGLE if rounded else MSO_SHAPE.RECTANGLE
    s = slide.shapes.add_shape(stype, left, top, width, height)
    s.fill.solid()
    s.fill.fore_color.rgb = fill_color
    if border_color:
        s.line.color.rgb = border_color
        s.line.width = Pt(line_pt)
    else:
        s.line.fill.background()
    if rounded:
        s.adjustments[0] = 0.04
    return s


def add_text(slide, left, top, width, height, text, size=10.5, bold=False, color=TEXT_MAIN, align=PP_ALIGN.LEFT, vcenter=False):
    tb = slide.shapes.add_textbox(left, top, width, height)
    tf = tb.text_frame
    tf.word_wrap = True
    tf.margin_left = tf.margin_right = Pt(4)
    tf.margin_top = tf.margin_bottom = Pt(2)
    if vcenter:
        tf.vertical_anchor = MSO_ANCHOR.MIDDLE
    p = tf.paragraphs[0]
    p.alignment = align
    r = p.add_run()
    r.text = text
    r.font.name = FONT
    r.font.size = Pt(size)
    r.font.bold = bold
    r.font.color.rgb = color
    return tb


def add_bullets(slide, left, top, width, height, items, size=9.2, space_after=2.5):
    tb = slide.shapes.add_textbox(left, top, width, height)
    tf = tb.text_frame
    tf.word_wrap = True
    tf.margin_left = tf.margin_right = Pt(4)
    tf.margin_top = tf.margin_bottom = Pt(2)
    for idx, (lead, body) in enumerate(items):
        p = tf.paragraphs[0] if idx == 0 else tf.add_paragraph()
        p.space_after = Pt(space_after)
        p.line_spacing = 1.15
        r1 = p.add_run()
        r1.text = f"• {lead}: "
        r1.font.name = FONT
        r1.font.size = Pt(size)
        r1.font.bold = True
        r1.font.color.rgb = TEXT_MAIN
        r2 = p.add_run()
        r2.text = body
        r2.font.name = FONT
        r2.font.size = Pt(size)
        r2.font.bold = False
        r2.font.color.rgb = TEXT_SUB


def add_header(slide, badge_text, badge_color, title, subtitle, page_str):
    add_rect(slide, Inches(0), Inches(0), Inches(13.333), Inches(7.5), BG_LIGHT)
    add_rect(slide, Inches(0), Inches(0), Inches(13.333), Inches(0.95), NAVY)

    b = add_rect(slide, Inches(0.40), Inches(0.14), Inches(2.55), Inches(0.30), badge_color, rounded=True)
    tf = b.text_frame
    tf.vertical_anchor = MSO_ANCHOR.MIDDLE
    p = tf.paragraphs[0]
    p.alignment = PP_ALIGN.CENTER
    r = p.add_run()
    r.text = badge_text
    r.font.name = FONT
    r.font.size = Pt(9.0)
    r.font.bold = True
    r.font.color.rgb = WHITE

    add_text(slide, Inches(3.08), Inches(0.10), Inches(9.3), Inches(0.38), title, size=17.2, bold=True, color=WHITE)
    add_text(slide, Inches(0.40), Inches(0.54), Inches(11.9), Inches(0.32), subtitle, size=9.8, bold=False, color=RGBColor(203, 213, 225))
    add_text(slide, Inches(12.35), Inches(0.14), Inches(0.60), Inches(0.30), page_str, size=9.5, bold=True, color=RGBColor(148, 163, 184), align=PP_ALIGN.RIGHT)


def build_overview_slide(prs):
    slide = prs.slides.add_slide(prs.slide_layouts[6])
    add_rect(slide, Inches(0), Inches(0), Inches(13.333), Inches(7.5), BG_LIGHT)

    # Top Hero Section Cover (Dark Navy)
    add_rect(slide, Inches(0), Inches(0), Inches(13.333), Inches(3.55), NAVY)

    # Top badge + page
    b = add_rect(slide, Inches(0.55), Inches(0.38), Inches(3.65), Inches(0.34), TEAL, rounded=True)
    tf = b.text_frame; tf.vertical_anchor = MSO_ANCHOR.MIDDLE
    p = tf.paragraphs[0]; p.alignment = PP_ALIGN.CENTER
    r = p.add_run(); r.text = "PART 04 · 물리적 병목 해부와 화이트박스 설계"
    r.font.name = FONT; r.font.size = Pt(9.5); r.font.bold = True; r.font.color.rgb = WHITE

    add_text(slide, Inches(12.25), Inches(0.38), Inches(0.65), Inches(0.30), "1 / 8", size=9.5, bold=True, color=RGBColor(148, 163, 184), align=PP_ALIGN.RIGHT)

    # Hero Title & Subtitle
    add_text(
        slide, Inches(0.55), Inches(0.88), Inches(12.2), Inches(0.70),
        "무작위 탐색이 아닌, 물리적 병목에서 출발한 설계",
        size=28.0, bold=True, color=WHITE,
    )
    add_text(
        slide, Inches(0.55), Inches(1.62), Inches(12.0), Inches(0.55),
        "단순 반복 시뮬레이션이나 블랙박스 탐색을 넘어, 창고 내부의 물리적 병목을 직접 찾아 원리에 맞는 해법을 단계적으로 설계·검증한 과정",
        size=12.0, bold=False, color=RGBColor(203, 213, 225),
    )

    # Contrast strip inside Hero
    add_rect(slide, Inches(0.55), Inches(2.38), Inches(5.85), Inches(0.86), SLATE_DARK, RGBColor(71, 85, 105), rounded=True, line_pt=1.0)
    add_text(
        slide, Inches(0.72), Inches(2.44), Inches(5.55), Inches(0.74),
        "블랙박스 대량 탐색 (MIP · 공동 ILS)\n• 점수가 낮아지는 조합을 사후 탐색 → Case별 최적 방향·대수·임계값 숫자 결정",
        size=9.4, bold=False, color=RGBColor(203, 213, 225), vcenter=True,
    )
    add_rect(slide, Inches(6.65), Inches(2.38), Inches(6.13), Inches(0.86), RGBColor(15, 76, 82), TEAL, rounded=True, line_pt=1.5)
    add_text(
        slide, Inches(6.82), Inches(2.44), Inches(5.80), Inches(0.74),
        "물리 병목 기반 화이트박스 설계 (본 파트)\n• ‘왜 막히는가’ 원인을 먼저 규명 → 단계별 규칙 뼈대 설계 & 반사실 정량 검증",
        size=9.4, bold=True, color=WHITE, vcenter=True,
    )

    # Bottom Compact 5-Step Overview Roadmap
    add_text(slide, Inches(0.55), Inches(3.72), Inches(12.2), Inches(0.32), "단계별 설계 및 검증 흐름 (OVERVIEW)", size=11.0, bold=True, color=NAVY)

    steps = [
        ("STEP 1", "초기 방향 (dir)", BLUE, "교차로 0.36분 고정 점유\n→ 이중 유량(평균·긴급)\n1단계 방향 선별"),
        ("STEP 2", "편승 회송 (de,max)", TEAL, "주차 진공(A-S1 0%) 해결\n→ 기존 대비 -2.5~-18.6%\n상위 50개 전부 채택"),
        ("STEP 3", "긴급 보류 (urg,min)", AMBER, "적체 원거리 함정 해결\n→ 추가 -0.1~-2.4% 절감\nC1·C3·C5 상위 채택"),
        ("STEP 4", "정밀 마무리 (DFS)", PURPLE, "깊이 4~5 급락 · 죽은 노드\n→ Exact 하한 99.9% 컷\nKMJ-V3 +0.43% 수렴"),
        ("STEP 5", "이식 강건성 & ML", RGBColor(14, 116, 144), "물리 뼈대 40회 보정\n→ 타 맵 +1.9~2.4% 근접\n+ GBDT 방향 Ranker"),
    ]
    for i, (st_no, st_t, col, desc) in enumerate(steps):
        x = Inches(0.55 + i * 2.50)
        add_rect(slide, x, Inches(4.12), Inches(2.26), Inches(2.28), WHITE, BORDER, rounded=True)
        add_rect(slide, x, Inches(4.12), Inches(2.26), Inches(0.34), col)
        add_text(slide, x + Inches(0.08), Inches(4.14), Inches(2.10), Inches(0.30), st_no, size=9.5, bold=True, color=WHITE, align=PP_ALIGN.CENTER, vcenter=True)
        add_text(slide, x + Inches(0.10), Inches(4.54), Inches(2.06), Inches(0.34), st_t, size=10.2, bold=True, color=NAVY, align=PP_ALIGN.CENTER)
        add_text(slide, x + Inches(0.10), Inches(4.94), Inches(2.06), Inches(1.36), desc, size=8.9, color=TEXT_SUB, align=PP_ALIGN.CENTER)
        if i < 4:
            arr = slide.shapes.add_shape(MSO_SHAPE.RIGHT_ARROW, x + Inches(2.29), Inches(5.12), Inches(0.18), Inches(0.24))
            arr.fill.solid(); arr.fill.fore_color.rgb = SLATE_DARK; arr.line.fill.background()

    # Bottom 1-line Thesis Bar
    add_rect(slide, Inches(0.55), Inches(6.60), Inches(12.23), Inches(0.54), BLUE_BG, BLUE, rounded=True, line_pt=1.0)
    add_text(
        slide, Inches(0.70), Inches(6.64), Inches(11.95), Inches(0.46),
        "핵심 명제: 상위 답들이 공유하는 트리 뼈대는 물리 원인 분석으로 설명되며, Case별 방향·대수·임계값은 시드 1~500 탐색이 완성했다.",
        size=9.8, bold=True, color=NAVY, align=PP_ALIGN.CENTER, vcenter=True,
    )


def build_insight_slide(prs, d):
    slide = prs.slides.add_slide(prs.slide_layouts[6])
    add_header(slide, d["badge"], d["badge_color"], d["title"], d["subtitle"], d["page"])

    # Card 1: Bottleneck
    add_rect(slide, Inches(0.40), Inches(1.10), Inches(6.02), Inches(1.85), WHITE, BORDER, rounded=True)
    add_rect(slide, Inches(0.40), Inches(1.10), Inches(0.09), Inches(1.85), RED)
    add_rect(slide, Inches(0.58), Inches(1.19), Inches(2.45), Inches(0.30), RED_BG, rounded=True)
    add_text(slide, Inches(0.64), Inches(1.20), Inches(2.35), Inches(0.28), "① 물리적 병목 진단", size=10.5, bold=True, color=RED)
    add_bullets(slide, Inches(0.58), Inches(1.56), Inches(5.72), Inches(1.32), d["step1"], size=10.5, space_after=5.0)

    a1 = slide.shapes.add_shape(MSO_SHAPE.DOWN_ARROW, Inches(3.26), Inches(2.98), Inches(0.30), Inches(0.18))
    a1.fill.solid(); a1.fill.fore_color.rgb = BLUE; a1.line.fill.background()

    # Card 2: Method & Scope
    add_rect(slide, Inches(0.40), Inches(3.19), Inches(6.02), Inches(1.85), WHITE, BORDER, rounded=True)
    add_rect(slide, Inches(0.40), Inches(3.19), Inches(0.09), Inches(1.85), BLUE)
    add_rect(slide, Inches(0.58), Inches(3.28), Inches(3.65), Inches(0.30), BLUE_BG, rounded=True)
    add_text(slide, Inches(0.64), Inches(3.29), Inches(3.55), Inches(0.28), d.get("step2_title", "② 검증 방법 및 성립 범위·한계"), size=10.5, bold=True, color=BLUE)
    add_bullets(slide, Inches(0.58), Inches(3.64), Inches(5.72), Inches(1.32), d["step2"], size=10.5, space_after=5.0)

    a2 = slide.shapes.add_shape(MSO_SHAPE.DOWN_ARROW, Inches(3.26), Inches(5.07), Inches(0.30), Inches(0.18))
    a2.fill.solid(); a2.fill.fore_color.rgb = TEAL; a2.line.fill.background()

    # Card 3: Tree Reflection
    add_rect(slide, Inches(0.40), Inches(5.28), Inches(6.02), Inches(1.94), WHITE, BORDER, rounded=True)
    add_rect(slide, Inches(0.40), Inches(5.28), Inches(0.09), Inches(1.94), TEAL)
    add_rect(slide, Inches(0.58), Inches(5.37), Inches(3.75), Inches(0.30), TEAL_BG, rounded=True)
    add_text(slide, Inches(0.64), Inches(5.38), Inches(3.65), Inches(0.28), d.get("step3_title", "③ 결정 트리 및 팀 상위 답안 반영"), size=10.5, bold=True, color=TEAL)
    add_bullets(slide, Inches(0.58), Inches(5.72), Inches(5.72), Inches(0.86), d["step3"], size=10.2, space_after=3.5)

    add_rect(slide, Inches(0.58), Inches(6.60), Inches(5.68), Inches(0.54), CODE_BG, BORDER, rounded=True)
    if d.get("formula_img"):
        slide.shapes.add_picture(d["formula_img"], Inches(0.62), Inches(6.62), width=Inches(5.60), height=Inches(0.50))
    else:
        add_text(slide, Inches(0.66), Inches(6.64), Inches(5.52), Inches(0.46), d["tree_rule"], size=9.2, bold=True, color=NAVY, vcenter=True)

    # Right Column: Quantitative Verification
    add_rect(slide, Inches(6.62), Inches(1.10), Inches(6.31), Inches(6.12), WHITE, BORDER, rounded=True)
    add_rect(slide, Inches(6.62), Inches(1.10), Inches(6.31), Inches(0.08), AMBER)
    add_text(slide, Inches(6.80), Inches(1.25), Inches(5.95), Inches(0.30), "④ 통제 실험 정량 결과 (비교군 및 % 명시)", size=11.5, bold=True, color=NAVY)

    add_rect(slide, Inches(6.80), Inches(1.60), Inches(5.95), Inches(0.48), AMBER_BG, RGBColor(252, 211, 77), rounded=True)
    add_text(slide, Inches(6.88), Inches(1.62), Inches(5.80), Inches(0.44), f"비교군: {d['control']}", size=9.3, bold=True, color=RGBColor(146, 64, 14), vcenter=True)

    rows = len(d["table"]) + 1
    t_shape = slide.shapes.add_table(rows, 4, Inches(6.80), Inches(2.18), Inches(5.95), Inches(2.26))
    tbl = t_shape.table
    for idx, w in enumerate([Inches(0.72), Inches(1.83), Inches(1.83), Inches(1.57)]):
        tbl.columns[idx].width = w

    for c_idx, h in enumerate(d["headers"]):
        cell = tbl.cell(0, c_idx)
        cell.fill.solid(); cell.fill.fore_color.rgb = SLATE_DARK
        cell.vertical_anchor = MSO_ANCHOR.MIDDLE
        p = cell.text_frame.paragraphs[0]; p.alignment = PP_ALIGN.CENTER
        r = p.add_run(); r.text = h; r.font.name = FONT; r.font.size = Pt(9.2); r.font.bold = True; r.font.color.rgb = WHITE

    for r_idx, rvals in enumerate(d["table"], start=1):
        bg = WHITE if r_idx % 2 == 1 else RGBColor(241, 245, 249)
        for c_idx, val in enumerate(rvals):
            cell = tbl.cell(r_idx, c_idx)
            cell.fill.solid(); cell.fill.fore_color.rgb = bg
            cell.vertical_anchor = MSO_ANCHOR.MIDDLE
            p = cell.text_frame.paragraphs[0]
            p.alignment = PP_ALIGN.CENTER if c_idx in (0, 3) else PP_ALIGN.LEFT
            r = p.add_run(); r.text = val; r.font.name = FONT; r.font.size = Pt(9.0)
            if c_idx == 0:
                r.font.bold = True; r.font.color.rgb = NAVY
            elif c_idx == 3:
                r.font.bold = True
                r.font.color.rgb = TEAL if val.startswith("-") else (PURPLE if val.startswith("+") else TEXT_SUB)
            else:
                r.font.color.rgb = TEXT_MAIN

    slide.shapes.add_picture(d["chart"], Inches(6.85), Inches(4.60), width=Inches(5.85), height=Inches(2.45))


def build_fair_comparison_slide(prs, ch_comp):
    slide = prs.slides.add_slide(prs.slide_layouts[6])
    add_header(
        slide,
        "FAIR VERIFICATION",
        TEAL,
        "팀 저장소(scores.json) 대조 — 인사이트의 설명 범위와 시드 1~500 탐색",
        "공유 패키지(공개 시드용 CSV)와 저장소 강건 답안(KMJ-V3)을 분리하여 팀 1~500 1등(4,323.78) 대비 %로 공정 비교",
        "7 / 8",
    )

    # Left: Fair Scoreboard Table (scores.json verified!)
    add_rect(slide, Inches(0.40), Inches(1.10), Inches(6.55), Inches(6.10), WHITE, BORDER, rounded=True)
    add_text(slide, Inches(0.58), Inches(1.24), Inches(6.20), Inches(0.30), "시드 1~500 공정 대조표 (팀 1등 대비 %, 반려 0건 기준)", size=11.0, bold=True, color=NAVY)

    t_shape = slide.shapes.add_table(7, 5, Inches(0.56), Inches(1.64), Inches(6.22), Inches(3.35))
    tbl = t_shape.table
    for idx, w in enumerate([Inches(0.76), Inches(1.46), Inches(1.42), Inches(1.29), Inches(1.29)]):
        tbl.columns[idx].width = w
    for c_idx, h in enumerate(["Case", "팀 1~500 1등", "저장소 KMJ-V3\n(팀 1등 대비 %)", "공개용 제출 CSV\n(1~500, 대비 %)", "공개용 CSV의\n11~15 점수"]):
        cell = tbl.cell(0, c_idx)
        cell.fill.solid(); cell.fill.fore_color.rgb = SLATE_DARK
        cell.vertical_anchor = MSO_ANCHOR.MIDDLE
        p = cell.text_frame.paragraphs[0]; p.alignment = PP_ALIGN.CENTER
        r = p.add_run(); r.text = h; r.font.name = FONT; r.font.size = Pt(8.2); r.font.bold = True; r.font.color.rgb = WHITE

    srows = [
        ["Case 1", "1,180.56 (jsm, 21대)", "1,183.70 (+0.27%)", "1,188.46 (+0.67%)", "1,174.64"],
        ["Case 2", "603.48 (jsm, 24대)", "616.68 (+2.19%)", "628.23 (+4.10%)", "613.28"],
        ["Case 3", "974.54 (kmj V3, 22대)", "974.54 (0.00%, 1위)", "977.13 (+0.27%)", "962.28"],
        ["Case 4", "790.42 (jsm, 18대)", "791.55 (+0.14%)", "793.46 (+0.38%)", "788.95"],
        ["Case 5", "774.78 (jsm, 22대)", "775.71 (+0.12%)", "786.99 (+1.58%)", "770.86"],
        ["합계", "4,323.78", "4,342.19 (+0.43%)", "4,374.27 (+1.17%)", "4,310.00"],
    ]
    for r_idx, rv in enumerate(srows, start=1):
        is_tot = (r_idx == 6)
        bg = TEAL_BG if is_tot else (WHITE if r_idx % 2 == 1 else RGBColor(241, 245, 249))
        for c_idx, val in enumerate(rv):
            cell = tbl.cell(r_idx, c_idx)
            cell.fill.solid(); cell.fill.fore_color.rgb = bg
            cell.vertical_anchor = MSO_ANCHOR.MIDDLE
            p = cell.text_frame.paragraphs[0]; p.alignment = PP_ALIGN.CENTER
            r = p.add_run(); r.text = val; r.font.name = FONT; r.font.size = Pt(8.1)
            r.font.bold = is_tot or (c_idx in (0, 1))
            r.font.color.rgb = TEAL if (is_tot or "0.00%" in val) else (PURPLE if "+4.10%" in val else TEXT_MAIN)

    add_bullets(
        slide,
        Inches(0.56),
        Inches(5.12),
        Inches(6.22),
        Inches(1.98),
        [
            ("투명한 답안 구분", "공개 시드(11~15)에 맞춘 CSV는 1~500에서 팀 1등보다 +1.17%(+50.5pt) 높으며, 1~500 기준 비교는 저장소 등록 강건해(KMJ-V3, +0.43%)와 분리해 평가해야 정확함."),
            ("Case 2 격차(+2.19%)의 원인", "팀 1등(603.48)은 qo max 2 → w 5노드·D3 계열 방향·24대를 시드 501~600 공동 ILS 탐색으로 찾아낸 결과로, 인사이트만으로는 대수(24 vs 26대)와 방향을 확정할 수 없었음."),
        ],
        size=8.7,
        space_after=4.0,
    )

    # Right: Top 50 answers structural prevalence + Final Thesis
    add_rect(slide, Inches(7.12), Inches(1.10), Inches(5.81), Inches(6.10), WHITE, BORDER, rounded=True)
    add_text(slide, Inches(7.30), Inches(1.24), Inches(5.45), Inches(0.30), "기존 대비 개선(%) vs 팀 1등 대비 차이(%) & 역할 분담", size=11.0, bold=True, color=NAVY)
    slide.shapes.add_picture(ch_comp, Inches(7.18), Inches(1.68), width=Inches(5.68), height=Inches(2.40))

    add_rect(slide, Inches(7.30), Inches(4.25), Inches(5.45), Inches(2.75), BLUE_BG, BLUE, rounded=True, line_pt=1.2)
    add_text(
        slide,
        Inches(7.44),
        Inches(4.36),
        Inches(5.18),
        Inches(2.55),
        "최종 정리 (인사이트 vs 탐색의 정확한 역할)\n\n"
        "• 인사이트의 역할 (필요조건 · 원인 설명):\n"
        "  팀 상위 답 50개 중 50개가 먼 차 회송(de,max), 47개가 도착/대기 구분(w)을 공유하는 물리적 이유를 반사실·절단 실험으로 규명.\n\n"
        "• 시드 1~500 탐색의 역할 (충분조건 · 수치 결정):\n"
        "  Case별 최적 방향(D1~D3), 로봇 대수(24대 vs 26대), 세부 임계값은 501~600 분리 시드 공동 ILS 및 MIP 탐색이 결정함.",
        size=8.9,
        bold=True,
        color=NAVY,
    )


def build_ml_extension_slide(prs, ch_ml):
    slide = prs.slides.add_slide(prs.slide_layouts[6])
    add_header(
        slide,
        "FUTURE · ML RANKER",
        PURPLE,
        "현업 고속 적용 제안 — 통로 방향(dir) 대리모델 (ML Ranker)",
        "Case 2(33,292개)·Case 4(2⁶²개) 같은 대규모 맵에서 그래프 피처 기반 LightGBM/GBDT Ranker로 하위 80~90%를 사전 제거",
        "8 / 8",
    )

    steps = [
        (
            "① 대규모 맵의 계산 병목",
            RED,
            RED_BG,
            [
                ("조합 폭발", "Case 2(33,292개), Case 4(2⁶²개) → 전수 시뮬레이션 불가."),
                ("거리 합 한계", "단순 거리 합 상위 10% 선별 시 Top-20 적중 10~15%."),
            ],
        ),
        (
            "② 그래프 피처 기반 ML Ranker (GBDT)",
            BLUE,
            BLUE_BG,
            [
                ("시뮬 없는 12피처", "적재 거리, 긴급 접근, 교차로 통과, 싱크 복귀, 공차 균형."),
                ("하위 80~90% 제거", "누적 채점 데이터로 학습 → 1초 만에 나쁜 방향 사전 제거."),
            ],
        ),
        (
            "③ 왜 '트리'가 아니라 '방향(dir)'인가?",
            TEAL,
            TEAL_BG,
            [
                ("트리 예측 실패", "팀 ml-surrogate: 리프 절벽 탓에 C2·C5 Top-10 적중 0/10."),
                ("방향의 매끄러움", "방향 성능은 물리량에 비례(Spearman 0.88~0.95) → 압도적 선별."),
            ],
        ),
    ]

    for idx, (st_title, col, bg_c, bullets) in enumerate(steps):
        y = Inches(1.12 + idx * 2.06)
        add_rect(slide, Inches(0.40), y, Inches(6.25), Inches(1.88), WHITE, BORDER, rounded=True)
        add_rect(slide, Inches(0.40), y, Inches(0.10), Inches(1.88), col)
        add_rect(slide, Inches(0.58), y + Inches(0.10), Inches(5.90), Inches(0.32), bg_c, rounded=True)
        add_text(slide, Inches(0.66), y + Inches(0.11), Inches(5.76), Inches(0.30), st_title, size=10.5, bold=True, color=col)
        add_bullets(slide, Inches(0.58), y + Inches(0.50), Inches(5.90), Inches(1.30), bullets, size=10.5, space_after=5.0)

    add_rect(slide, Inches(6.85), Inches(1.12), Inches(6.08), Inches(6.08), WHITE, BORDER, rounded=True)
    add_rect(slide, Inches(6.85), Inches(1.12), Inches(6.08), Inches(0.08), PURPLE)
    add_text(slide, Inches(7.05), Inches(1.26), Inches(5.70), Inches(0.30), "④ ML 방향 Ranker 5-Fold 교차검증 결과 (kmj_v7)", size=11.0, bold=True, color=NAVY)

    add_rect(slide, Inches(7.05), Inches(1.62), Inches(5.68), Inches(0.48), PURPLE_BG, RGBColor(196, 181, 253), rounded=True)
    add_text(slide, Inches(7.14), Inches(1.65), Inches(5.50), Inches(0.42), "비교군: 정적 거리 합(sum_fd) 상위 10% 선별 vs GBDT 방향 Ranker 상위 10% 선별 (30시드 기준)", size=8.6, bold=True, color=PURPLE, vcenter=True)

    t_shape = slide.shapes.add_table(4, 4, Inches(7.05), Inches(2.22), Inches(5.68), Inches(1.75))
    tbl = t_shape.table
    for idx, w in enumerate([Inches(1.10), Inches(1.52), Inches(1.52), Inches(1.54)]):
        tbl.columns[idx].width = w
    for c_idx, h in enumerate(["지표 (5-Fold)", "Case 2 (sum_fd)", "Case 2 (GBDT)", "Case 5 (GBDT)"]):
        cell = tbl.cell(0, c_idx)
        cell.fill.solid(); cell.fill.fore_color.rgb = SLATE_DARK
        cell.vertical_anchor = MSO_ANCHOR.MIDDLE
        p = cell.text_frame.paragraphs[0]; p.alignment = PP_ALIGN.CENTER
        r = p.add_run(); r.text = h; r.font.name = FONT; r.font.size = Pt(8.6); r.font.bold = True; r.font.color.rgb = WHITE

    mrows = [
        ["Spearman ρ", "0.5570", "0.8826", "0.9531 (vs 0.21)"],
        ["Top-20 @10%", "15.0%", "95.0% (6.3배)", "75.0% (7.5배)"],
        ["탐색 절감 효과", "C5 1위 누락(+13%)", "상위20% 내 100%", "상위5% 내 1위 포착"],
    ]
    for r_idx, rv in enumerate(mrows, start=1):
        bg = WHITE if r_idx % 2 == 1 else RGBColor(241, 245, 249)
        for c_idx, val in enumerate(rv):
            cell = tbl.cell(r_idx, c_idx)
            cell.fill.solid(); cell.fill.fore_color.rgb = bg
            cell.vertical_anchor = MSO_ANCHOR.MIDDLE
            p = cell.text_frame.paragraphs[0]; p.alignment = PP_ALIGN.CENTER
            r = p.add_run(); r.text = val; r.font.name = FONT; r.font.size = Pt(8.4)
            r.font.bold = (c_idx in (0, 2, 3))
            r.font.color.rgb = TEAL if c_idx in (2, 3) else TEXT_MAIN

    slide.shapes.add_picture(ch_ml, Inches(7.00), Inches(4.12), width=Inches(5.78), height=Inches(2.38))

    add_text(
        slide,
        Inches(7.05),
        Inches(6.58),
        Inches(5.68),
        Inches(0.54),
        "• 중요 피처: C2 공차 균형(44.2%)·긴급 접근(13.7%) / C5 싱크 복귀 거리(73.6%) → 앞선 물리 인사이트와 동일한 변수가 지배.",
        size=8.4,
        bold=True,
        color=TEXT_SUB,
    )


def main():
    prs = Presentation()
    prs.slide_width = Inches(13.333)
    prs.slide_height = Inches(7.5)

    ch1 = make_stacked_junc_chart("ch1_junc.png")
    ch2 = make_delta_chart(
        "ch2_demax.png",
        ["Case 1", "Case 2", "Case 3", "Case 4", "Case 5"],
        [-3.65, -18.59, -3.40, -2.50, -7.13],
        "동일 트리에서 de,max 리프 1노드 부착 시 비용 절감률 (%)",
        ylabel="비용 변화율 (%)",
        fmt="{:+.1f}%",
    )
    ch3 = make_delta_chart(
        "ch3_urgmin.png",
        ["Case 1", "Case 2", "Case 3", "Case 4", "Case 5"],
        [-1.81, -0.45, -0.75, -0.12, -2.43],
        "동일 7노드 트리 내 urg,max → urg,min 단일 교체 변화율 (%)",
        ylabel="비용 변화율 (%)",
        fmt="{:+.2f}%",
    )
    ch4 = make_grouped_chart(
        "ch4_prune.png",
        ["Case 2\n(9,341 리프)", "Case 5\n(8,510 리프)", "5개 Case 전체\n(31,066 리프)"],
        [100.0, 100.0, 100.0],
        [99.9, 99.9, 69.9],
        "완성 리프 전체 (100%)",
        "Exact 하한 조기 가지치기 (%)",
        "순서통계량 Exact 하한 오차 0% 조기 가지치기율 (%)",
        ylabel="비율 (%)",
        val_fmt="{:.1f}%",
    )
    f_dir = make_formula_img(
        "formula_dir.png",
        r"$\min_{\mathrm{dir}}\; f_{\mathrm{urg}}(\mathrm{dir}) \quad \mathrm{s.t.} \quad f_{\mathrm{avg}}(\mathrm{dir}) \leq k \cdot \min f_{\mathrm{avg}} \;\; (k \in (1.05,\, 1.20])$",
        figsize=(5.60, 0.50),
        fontsize=10.0,
    )
    f_lb = make_formula_img(
        "formula_lb.png",
        [
            r"$LB^{(k)} = 15n + 0.6\lambda \frac{\sum_{i=1}^{k} W_i}{N_{\max}} + 100 \cdot \mathrm{Top}_{(K_{\mathrm{top}}+1)}(wu_{1..k}) \leq C_{1..5}$",
            r"$K_{\mathrm{top}} = (M_{\max} - 1) - \lfloor 0.95(M_{\max} - 1) \rfloor \;\; (\mathrm{if}\; LB^{(k)} \geq UB \Rightarrow \mathrm{prune})$",
        ],
        figsize=(5.60, 0.50),
        fontsize=8.8,
    )
    ch5 = make_grouped_chart(
        "ch5_transfer.png",
        ["Case 3", "Case 4", "Case 5"],
        [-10.1, -12.1, -28.4],
        [8.2, 1.9, 2.4],
        "무보정 이식 대비 절감률 (%)",
        "팀 1~500 기준안 대비 차이 (+%)",
        "40회 보정 효과: ① 무보정 대비 절감(%) & ② 팀 기준안 대비 차이(%)",
        ylabel="변화 / 차이 (%)",
        val_fmt="{:+.1f}%",
    )
    ch_comp = make_grouped_chart(
        "ch_comp.png",
        ["C1", "C2", "C3", "C4", "C5", "합계"],
        [-0.89, -21.70, -3.11, -6.20, -7.32, -6.99],
        [0.27, 2.19, 0.00, 0.14, 0.12, 0.43],
        "초기 팀 답안(4,669) 대비 개선 (%)",
        "팀 1~500 1등(4,324) 대비 차이 (+%)",
        "시드 1~500: ① 초기 팀 답안 대비 개선(%) & ② 팀 1등 대비 차이(%)",
        ylabel="비율 (%)",
        val_fmt="{:+.2f}%",
    )
    ch_ml = make_grouped_chart(
        "ch_ml.png",
        ["Case 2 (1,600 SCC)", "Case 5 (324 전수)"],
        [15.0, 10.0],
        [95.0, 75.0],
        "정적 거리 합 sum_fd (@10%)",
        "GBDT 방향 Ranker (@10%)",
        "상위 10% 선별 예산 내 진짜 상위 20개 방향 적중률 (5-Fold, %)",
        ylabel="Top-20 적중률 (%)",
        val_fmt="{:.0f}%",
    )

    build_overview_slide(prs)

    insights = [
        {
            "badge": "STEP 1 · 초기 방향(dir) 설계",
            "badge_color": BLUE,
            "page": "2 / 8",
            "title": "교차로 0.36분 고정 점유 → 이중 유량 기반 방향(dir) 선별",
            "subtitle": "트리가 아닌 1단계 통로 방향(dir)에서만 반영: 평균 부하 상한 제약 하에 긴급 복귀 지연 최소 방향 선별",
            "step2_title": "② 이중 유량 계산 및 방향 선별 수식",
            "step3_title": "③ 트리가 아닌 통로 방향(dir)에만 반영한 이유",
            "step1": [
                ("0.36분 고정 점유 (차수 ≥ 3)", "1대만 지나도 0.36분 소요 → C2·C4·C5 비용의 85~86%가 통과 횟수."),
                ("단순 거리 합 역설", "최단거리 합만 줄이면 긴급 복귀 붕괴로 +51.6pt(+6.7%) 악화."),
            ],
            "step2": [
                ("0.36분 내장 이중 유량", "평균 부하(SPFA 공차 MCMF+대기) & 긴급 복귀 지연을 시뮬 없이 계산."),
                ("제약 선별 & 한계", "평균 +5~20% 대역에서 긴급 최소 dir 선별 (C3 반례; 최종 MIP·ILS)."),
            ],
            "step3": [
                ("트리 직접 삽입 실패", "공차 거리(de)에 교차로 벌점 혼합 시 전 Case +159~+529pt 악화."),
                ("1단계 방향 전용", "교차로는 dir 확정에만 반영, 2단계 트리는 거리 분포에 별도 맞춤."),
            ],
            "tree_rule": "",
            "formula_img": f_dir,
            "control": "각 Case 현행 해 vs 교차로 대기만 제거(No-Contention) 및 0.36t 완전 제거(Zero-0.36t) 반사실 대조 (200~500시드)",
            "headers": ["Case", "고정 0.36t 비중", "충돌 대기 비중", "방향 대역 관찰 (11~15)"],
            "table": [
                ["C1", "58.4%", "41.6%", "fixedDir (방향 고정)"],
                ["C2", "84.9%", "15.1%", "+16.5% 대역 (B0 대비 -31.3%)"],
                ["C3", "68.1%", "31.9%", "+1.8% 대역 (B0 최적 · 반례)"],
                ["C4", "86.3%", "13.7%", "+6.9% 대역 (B0 대비 -4.6%)"],
                ["C5", "86.0%", "14.0%", "+16.9% 대역 (B0 대비 -11.2%)"],
            ],
            "chart": ch1,
        },
        {
            "badge": "STEP 2 · 트리 원리 ① (편승 회송)",
            "badge_color": TEAL,
            "page": "3 / 8",
            "title": "Step 1 방향 위에 편승 회송(de,max) 추가 → 최대 -18.6% 급락",
            "subtitle": "팀 공통 핵심 원리(pjh 초기 발굴·G1/G2): 빈 차 선이동은 손해(+8~27%)이나 일반 주문 편승은 상위 50개 답안 전부가 채택",
            "step1": [
                ("주차 진공 (C5 A-S1 0%)", "빈 차 50%여도 긴급 출발지 앞이 비어 긴급 꼬리(P₉₅) 52.1% 유발."),
                ("빈 차 선이동 역설", "미리 옮기면 교차로 2배·즉시 배차 붕괴 → 전 Case +8~27% 손해."),
            ],
            "step2": [
                ("리프 절단(Ablation) 검증", "상위 1~5노드는 STTF와 0.1pt 차이 → de,max 1노드 추가 시 -18.6% 급락."),
                ("팀 상위 50개 전부 채택", "50/50 모두 포함. 없는 STTF는 팀 1등보다 C2 +26.2%, C5 +21.2% 비쌈."),
            ],
            "step3": [
                ("유상 주문 편승 회송", "새 일반 주문 도착 시 가까운 차 보호 + 먼 빈 차(de > th) 호출."),
                ("C2 1등(603.48) 구조", "jsm ILS 24대·D3 5노드(qo→w→urg→dl)도 말단에 de max 87.5 사용."),
            ],
            "tree_rule": "[2단계 절감] Step 1 dir 위에서 새 일반 주문(w≈0) 말단에 de,max 1노드 추가 ➔ C2 761.9 → 620.2 (-18.6%), C5 833.8 → 774.4 (-7.1%)",
            "control": "동일 트리에서 말단 de,max 1노드 부착 전(Prefix) vs 부착 후 비용 변화율 (200~500시드) 및 팀 1등 대비 STTF 손실(%)",
            "headers": ["Case", "de,max 부착 전→후", "절감률 (%)", "회송 없는 STTF (vs 1등)"],
            "table": [
                ["C1", "1,230.44 → 1,185.50", "-3.65% (-44.9pt)", "팀 1등 대비 +7.2%"],
                ["C2", "761.87 → 620.19", "-18.59% (-141.7pt)", "팀 1등 대비 +26.2%"],
                ["C3", "Node8+9 결합 효과", "-3.40% (-34.2pt)", "팀 1등 대비 +4.9%"],
                ["C4", "810.86 → 790.57", "-2.50% (-20.3pt)", "팀 1등 대비 +3.7%"],
                ["C5", "833.78 → 774.35", "-7.13% (-59.4pt)", "팀 1등 대비 +21.2%"],
            ],
            "chart": ch2,
        },
        {
            "badge": "STEP 3 · 트리 원리 ② (긴급 보류)",
            "badge_color": AMBER,
            "page": "4 / 8",
            "title": "Step 2 트리 위에 먼 긴급 보류(urg,min) 추가 → 추가 -0.1~-2.4% 절감",
            "subtitle": "동일 7노드 이중 체제 트리에서 단일 노드 교체로 5개 Case 모두 개선 (실제 팀 1~500 1등엔 C1·C3·C5 조건부 채택)",
            "step1": [
                ("원거리 긴급 우선 함정", "적체(w>0) 시 먼 빈 차가 긴급 잡으면 이동만 4분+ → P₉₅ 악화 확정."),
                ("C1 반사실 제거 검증", "최종 답에서 urg,min 단 1노드 제거 시 +18.66pt(+1.59%) 즉시 폭등."),
            ],
            "step2": [
                ("단일 노드 교체 (max → min)", "동일 7노드 트리에서 5개 Case 모두 -0.12% ~ -2.43% 추가 절감."),
                ("Case별 조건부 채택", "팀 1~500 1등엔 C1·C3·C5 채택, C2(5노드)·C4 강건 상위엔 미채택."),
            ],
            "step3": [
                ("적체 구간 거리별 분업", "먼 차(de > th)는 안 급한 일반 주문 처리(urg,min), 긴급은 가까운 차에 양보."),
                ("적용 조건 요약", "적체 경합이 큰 C1·C3·C5에서 핵심 작동 (C4는 방향·대수가 96%)."),
            ],
            "tree_rule": "[3단계 절감] 적체(w > eps) & 원거리(de > th) 분기를 urg,max → urg,min 교체 ➔ 추가 -0.12~-2.43% (C1 최종 해 제거 시 +18.7pt)",
            "control": "동일 7노드 기본 이중 체제 트리에서 원거리 대기 1노드만 urg,max → urg,min 교체 시 순수 절감률(%) 및 팀 1등 채택 여부",
            "headers": ["Case", "단일 노드 순수 절감", "절감률 (%)", "팀 1~500 상위 채택"],
            "table": [
                ["C1", "-21.84pt (최종 제거 +18.7pt)", "-1.81%", "채택 (1등 8e74 포함)"],
                ["C2", "-3.27pt (기본 7노드 기준)", "-0.45%", "미채택 (5노드 qo→w)"],
                ["C3", "-7.69pt (기본 7노드 기준)", "-0.75%", "채택 (1등 0f61 포함)"],
                ["C4", "-0.97pt (기본 7노드 기준)", "-0.12%", "강건 상위 5개 미채택"],
                ["C5", "-23.36pt (기본 7노드 기준)", "-2.43%", "채택 (1등 774.78 포함)"],
            ],
            "chart": ch3,
        },
        {
            "badge": "STEP 4 · 정밀 마무리 (Exact DFS-BnB)",
            "badge_color": PURPLE,
            "page": "5 / 8",
            "title": "깊이 4~5 정밀 탐색 마무리 — 순서통계량 Exact 하한 DFS-BnB + N2 격자",
            "subtitle": "Step 1~3으로 만든 방향·트리 뼈대 위에서 깊이 5 완성 트리를 오차 0% 하한으로 정밀 검증해 최종 바닥에 수렴",
            "step2_title": "② 순서통계량 100% 수학적 하한 공식 및 증명",
            "step3_title": "③ 루트 고정 · N2 격자 결합 및 최종 수렴",
            "step1": [
                ("깊이 1~3 평탄 → 4~5 급락", "깊이 3까지 STTF와 0.1pt 차이 → 중간 가지치기(BestFS·GA) 실패."),
                ("죽은 노드 불변식", "w=0 이면 qo=1 (37.7만 건 0예외) → 불필요한 분기 제거."),
            ],
            "step2": [
                ("고정 상수 (워밍업 이후)", "전체·긴급 주문 상한과 95% 초과 순위 개수는 트리와 무관한 상수."),
                ("오차 0% 증명 (하단 수식)", "남은 시드 대기 ≥ 0 & 누적 상위 (K+1)번째 값 ≤ 전체 P₉₅ 100% 보장."),
            ],
            "step3": [
                ("w 고정 + N2 격자 마무리", "완성 트리 31,066개 중 21,723개(C2·C5 99.9%) 오차 0% 조기 컷."),
                ("최종 수렴 (팀 1등 대비)", "공개 C2 613.28(+0.02%), 강건 KMJ-V3 1~500 전체 +0.43% 수렴."),
            ],
            "tree_rule": "",
            "formula_img": f_lb,
            "control": "Step 1~3 이후 최종 정밀 탐색: 완성 리프 31,066개 Exact-LB 가지치기율 및 팀 1등 대비 최종 점수 차이(%)",
            "headers": ["Case", "Exact 가지치기율", "공개 11~15 (vs 1등)", "강건 KMJ-V3 (vs 1등)"],
            "table": [
                ["C1", "576 / 3,354 (나머지 반려)", "1,174.64 (+0.38%)", "1,183.70 (+0.27%)"],
                ["C2", "9,329 / 9,341 (99.87%)", "613.28 (+0.02%)", "616.68 (+2.19%)"],
                ["C3", "2,292 / 6,339 (나머지 반려)", "962.28 (0.00%)", "974.54 (0.00%, 1위)"],
                ["C4", "1,022 / 3,522 (29.0%)", "788.95 (0.00%)", "791.55 (+0.14%)"],
                ["C5", "8,504 / 8,510 (99.93%)", "770.86 (+0.01%)", "775.71 (+0.12%)"],
            ],
            "chart": ch4,
        },
        {
            "badge": "STEP 5 · 귀결: 구조 이식(Transfer)",
            "badge_color": RGBColor(14, 116, 144),
            "page": "6 / 8",
            "title": "물리 병목 해결의 귀결 — 다른 지도로 이식(Transfer)해도 강건한 뼈대",
            "subtitle": "Step 3~4의 물리 원리(w-루트 이중 체제 + 편승 회송)를 직접 해결했기에 타 맵 이식 + 40회 보정만으로 2%대 강건성 확보",
            "step1": [
                ("무보정 이식 붕괴", "숫자까지 그대로 옮기면 C1 반려(1~46건), C3~C5 +15.9~+43.0% 손실."),
                ("방향-트리 결합 (+68.7%)", "같은 C2도 방향만 바꾸면 614.4 → 1,036.4 폭등 → 숫자는 지도별 재조정."),
            ],
            "step2": [
                ("구조 100% 고정 + 숫자 40회", "w-루트 뼈대 그대로 임계값만 40회 보정 → 무보정 대비 -10~-28% 급락."),
                ("팀 기준안 +1.9~2.4% 근접", "C2 urg 루트는 C5 +25.4% 정체 vs w-루트 뼈대는 C4 +1.9%·C5 +2.4%."),
            ],
            "step3": [
                ("강건성의 이유", "암기 숫자가 아닌 물리 원리(편승 회송·이중 체제)를 뼈대에 담았기 때문."),
                ("현업 확장 (Zone ID)", "관제 구역 ID 직접 참조 시 Case 1 기준 추가 약 -7%(-84pt) 절감 여지."),
            ],
            "tree_rule": "[귀결] 물리 병목으로 설계한 트리 뼈대(Node 1=w 이중 체제)는 타 맵 이식 시에도 강건 — 40회 숫자 보정만으로 2%대 수렴",
            "control": "시드 1~500 기준: ① 무보정 이식 대비 40회 보정 절감률(%) & ② 팀 1~500 기준안 대비 최종 남은 차이(%)",
            "headers": ["적용 맵", "그대로 이식 손실", "골격+40회 남은 차이", "무보정 대비 절감"],
            "table": [
                ["C1", "반려 (1~46건)", "+6.1% (1,256.15, 반려 0)", "반려 완전 해소"],
                ["C2", "기준 출발 맵", "—", "urg 5노드 출발점"],
                ["C3", "+20.4% (1,173.39)", "+8.2% (1,054.72)", "-10.1% (-118.7pt)"],
                ["C4", "+15.9% (917.41)", "+1.9% (806.77)", "-12.1% (-110.6pt)"],
                ["C5", "+43.0% (1,109.34)", "+2.4% (794.50)", "-28.4% (-314.8pt)"],
            ],
            "chart": ch5,
        },
    ]

    for item in insights:
        build_insight_slide(prs, item)

    build_fair_comparison_slide(prs, ch_comp)
    build_ml_extension_slide(prs, ch_ml)

    prs.save(PPTX_PATH)
    print(f"Saved peer-review-verified 8-slide PPTX: {PPTX_PATH}")


if __name__ == "__main__":
    main()
