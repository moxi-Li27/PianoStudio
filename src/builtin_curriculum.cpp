#include "song_library.h"
#include "song_utils.h"

namespace piano {

// ============================================================================
// Built-in 3-Book Progressive Piano Curriculum (15 Musically Verified Lessons)
// ============================================================================
void SongLibrary::buildCurriculum() {
    // MIDI note constants for clean, bug-free engraving
    constexpr int E2 = 40, G2 = 43, A2 = 45, B2 = 47;
    constexpr int C3 = 48, D3 = 50, E3 = 52, F3 = 53, G3 = 55, Gs3 = 56, A3 = 57, B3 = 59;
    constexpr int C4 = 60, D4 = 62, E4 = 64, F4 = 65, Fs4 = 66, G4 = 67, Gs4 = 68, A4 = 69, B4 = 71;
    constexpr int C5 = 72, D5 = 74, Ds5 = 75, E5 = 76, F5 = 77, G5 = 79;

    // ------------------------------------------------------------------------
    // BOOK 1 · 零基础入门（对标小汤 1 进度）
    // ------------------------------------------------------------------------
    {
        SongData s{};
        s.id = "b1_l1_middle_c";
        s.title = L"1-1 认识中央 C 与基础节拍";
        s.bookTitle = L"第一册 · 零基础入门";
        s.lessonTip = L"【本课重点】双大拇指(1指)轻放中央 C4：右手负责 C4-D4-E4，左手负责 C4-B3-A3。感受四分(1拍)、二分(2拍)、全音符(4拍)的稳定时值。";
        s.bookIndex = 0; s.defaultBpm = 72; s.beatsPerBar = 4; s.beatUnit = 4;
        // Bar 1-4: Right hand C4-D4-E4
        appendVoice(s, 0, 0.0, {
            {C4,1,1},{C4,1,1},{D4,1,2},{D4,1,2},
            {E4,2,3},{D4,2,2},
            {C4,1,1},{D4,1,2},{E4,1,3},{D4,1,2},
            {C4,4,1}
        });
        // Bar 5-8: Left hand C4-B3-A3
        appendVoice(s, 1, 16.0, {
            {C4,1,1},{C4,1,1},{B3,1,2},{B3,1,2},
            {A3,2,3},{B3,2,2},
            {C4,1,1},{B3,1,2},{A3,1,3},{B3,1,2},
            {C4,4,1}
        });
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b1_l2_five_finger_relay";
        s.title = L"1-2 左右手五指接力漫步";
        s.bookTitle = L"第一册 · 零基础入门";
        s.lessonTip = L"【本课重点】右手 1-5 指摆在 C4–G4，左手 5-1 指摆在 F3–C4。左右手像对话一样交替接力，保持手腕自然放松不僵硬。";
        s.bookIndex = 0; s.defaultBpm = 80; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            {C4,1,1},{D4,1,2},{E4,1,3},{F4,1,4}, {G4,2,5},{E4,2,3},
            {0,8,0},
            {G4,1,5},{F4,1,4},{E4,1,3},{D4,1,2}, {C4,2,1},{E4,2,3},
            {0,4,0}, {C4,4,1}
        });
        appendVoice(s, 1, 8.0, {
            {C4,1,1},{B3,1,2},{A3,1,3},{G3,1,4}, {F3,2,5},{G3,2,4},
            {0,8,0},
            {G3,1,4},{A3,1,3},{B3,1,2},{G3,1,4}, {C4,4,1}
        });
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b1_l3_mary_lamb";
        s.title = L"1-3 玛丽有只小羊羔（左手长音托底）";
        s.bookTitle = L"第一册 · 零基础入门";
        s.lessonTip = L"【本课重点】人生第一次双手同时弹！左手只需每小节第 1 拍轻按住 C3 或 G3 托底，右手专注弹稳五指旋律。";
        s.bookIndex = 0; s.defaultBpm = 88; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            {E4,1,3},{D4,1,2},{C4,1,1},{D4,1,2},
            {E4,1,3},{E4,1,3},{E4,2,3},
            {D4,1,2},{D4,1,2},{D4,2,2},
            {E4,1,3},{G4,1,5},{G4,2,5},
            {E4,1,3},{D4,1,2},{C4,1,1},{D4,1,2},
            {E4,1,3},{E4,1,3},{E4,1,3},{E4,1,3},
            {D4,1,2},{D4,1,2},{E4,1,3},{D4,1,2},
            {C4,4,1}
        });
        appendVoice(s, 1, 0.0, {
            {C3,4,5},{C3,4,5},{G3,4,1},{C3,4,5},
            {C3,4,5},{C3,4,5},{G3,4,1},{C3,4,5}
        });
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b1_l4_twinkle";
        s.title = L"1-4 小星星（双手经典启蒙）";
        s.bookTitle = L"第一册 · 零基础入门";
        s.lessonTip = L"【本课重点】右手覆盖 C4–A4（弹 A4 时 5 指微向右伸一下），左手每两拍换一次低音（C3 / F3 / G3），练稳双手同步落键！";
        s.bookIndex = 0; s.defaultBpm = 88; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            {C4,1,1},{C4,1,1},{G4,1,5},{G4,1,5}, {A4,1,5},{A4,1,5},{G4,2,4},
            {F4,1,3},{F4,1,3},{E4,1,2},{E4,1,2}, {D4,1,2},{D4,1,2},{C4,2,1},
            {G4,1,5},{G4,1,5},{F4,1,4},{F4,1,4}, {E4,1,3},{E4,1,3},{D4,2,2},
            {G4,1,5},{G4,1,5},{F4,1,4},{F4,1,4}, {E4,1,3},{E4,1,3},{D4,2,2},
            {C4,1,1},{C4,1,1},{G4,1,5},{G4,1,5}, {A4,1,5},{A4,1,5},{G4,2,4},
            {F4,1,3},{F4,1,3},{E4,1,2},{E4,1,2}, {D4,1,2},{D4,1,2},{C4,2,1}
        });
        appendVoice(s, 1, 0.0, {
            {C3,2,5},{E3,2,3}, {F3,2,2},{E3,2,3},
            {D3,2,4},{C3,2,5}, {G3,2,1},{C3,2,5},
            {E3,2,3},{D3,2,4}, {C3,2,5},{G3,2,1},
            {E3,2,3},{D3,2,4}, {C3,2,5},{G3,2,1},
            {C3,2,5},{E3,2,3}, {F3,2,2},{E3,2,3},
            {D3,2,4},{C3,2,5}, {G3,2,1},{C3,2,5}
        });
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b1_l5_ode_to_joy";
        s.title = L"1-5 贝多芬《欢乐颂》（含 1./2. 反复跳房子）";
        s.bookTitle = L"第一册 · 零基础入门";
        s.lessonTip = L"【本课重点】右手固定 C4–G4 五指！体验真实乐谱反复记号：第 1 遍弹进「1. 房子」遇到 :|| 自动跳回第 1 小节；第 2 遍自动跳过 1. 房子进入「2. 房子」结束！";
        s.bookIndex = 0; s.defaultBpm = 92; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            // Bar 1-3 (shared)
            {E4,1,3},{E4,1,3},{F4,1,4},{G4,1,5},
            {G4,1,5},{F4,1,4},{E4,1,3},{D4,1,2},
            {C4,1,1},{C4,1,1},{D4,1,2},{E4,1,3},
            // Bar 4: Volta 1. (:||)
            {E4,1.5,3},{D4,0.5,2},{D4,2,2},
            // Bar 5: Volta 2. (||)
            {D4,1.5,2},{C4,0.5,1},{C4,2,1}
        });
        addChord(s, 1, 0.0, 4.0, {C3, G3});
        addChord(s, 1, 4.0, 4.0, {G2, G3});
        addChord(s, 1, 8.0, 4.0, {C3, G3});
        addChord(s, 1, 12.0, 4.0, {G2, G3});
        addChord(s, 1, 16.0, 2.0, {G2, G3});
        addChord(s, 1, 18.0, 2.0, {C3, G3});
        s.repeats.push_back({ 0, 3, 3, 4 }); // Repeat bars 1..4; 1st ending = bar 4, 2nd ending = bar 5
        s.dynamics = { {0.0, L"mf"}, {16.0, L"f"} };
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    // ------------------------------------------------------------------------
    // BOOK 2 · 双手协调进阶（对标小汤 2 / 拜厄前段）
    // ------------------------------------------------------------------------
    {
        SongData s{};
        s.id = "b2_l1_lightly_row";
        s.title = L"2-1 划小船（左手双音律动伴奏）";
        s.bookTitle = L"第二册 · 双手协调进阶";
        s.lessonTip = L"【本课重点】右手连贯歌唱，左手开始练「柱式双音」节奏推进。建议先选「只练左手」听着右手伴奏练顺，再切回「双手」合奏！";
        s.bookIndex = 1; s.defaultBpm = 96; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            {G4,1,5},{E4,1,3},{E4,2,3},
            {F4,1,4},{D4,1,2},{D4,2,2},
            {C4,1,1},{D4,1,2},{E4,1,3},{F4,1,4},
            {G4,1,5},{G4,1,5},{G4,2,5},
            {G4,1,5},{E4,1,3},{E4,2,3},
            {F4,1,4},{D4,1,2},{D4,2,2},
            {C4,1,1},{E4,1,3},{G4,1,5},{G4,1,5},
            {C4,4,1}
        });
        for (int bar = 0; bar < 8; ++bar) {
            double b = bar * 4.0;
            bool isG = (bar == 1 || bar == 5);
            if (isG) {
                appendVoice(s, 1, b, { {G3,2,1},{D3,2,4} });
            } else if (bar == 7) {
                addChord(s, 1, b, 4.0, {C3, E3, G3});
            } else {
                appendVoice(s, 1, b, { {C3,1,5},{G3,1,1},{E3,1,3},{G3,1,1} });
            }
        }
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b2_l2_happy_birthday";
        s.title = L"2-2 生日快乐（3/4 拍圆舞曲律动）";
        s.bookTitle = L"第二册 · 双手协调进阶";
        s.lessonTip = L"【本课重点】体验 3/4 拍「强-弱-弱」圆舞曲摇曳感：左手第 1 拍弹低音根音，第 2、3 拍轻巧点出和弦（蹦-嚓-嚓）。";
        s.bookIndex = 1; s.defaultBpm = 100; s.beatsPerBar = 3; s.beatUnit = 4;
        // Start with 1-beat pickup on beat 2 -> aligned neatly at beat 0 (with 2-beat pickup bar)
        appendVoice(s, 0, 2.0, {
            {G4,0.5,1},{G4,0.5,1},
            {A4,1,2},{G4,1,1},{C5,1,4}, {B4,2,3},{G4,0.5,1},{G4,0.5,1},
            {A4,1,2},{G4,1,1},{D5,1,5}, {C5,2,4},{G4,0.5,1},{G4,0.5,1},
            {G5,1,5},{E5,1,3},{C5,1,2}, {B4,1,2},{A4,1,1},{F5,0.5,5},{F5,0.5,5},
            {E5,1,4},{C5,1,2},{D5,1,3}, {C5,3,2}
        });
        auto waltzBar = [&](double beat, int bass, std::initializer_list<int> top) {
            appendVoice(s, 1, beat, {{bass, 1.0, 5, 80}});
            addChord(s, 1, beat + 1.0, 1.0, top, 66);
            addChord(s, 1, beat + 2.0, 1.0, top, 64);
        };
        waltzBar(3.0,  C3, {E3, G3});
        waltzBar(6.0,  G2, {F3, G3});
        waltzBar(9.0,  G2, {F3, G3});
        waltzBar(12.0, C3, {E3, G3});
        waltzBar(15.0, C3, {E3, G3});
        waltzBar(18.0, F3, {A3, C4});
        waltzBar(21.0, G2, {F3, G3});
        addChord(s, 1, 24.0, 3.0, {C3, E3, G3}, 78);
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b2_l3_jingle_bells";
        s.title = L"2-3 铃儿响叮当（欢快节奏与三和弦）";
        s.bookTitle = L"第二册 · 双手协调进阶";
        s.lessonTip = L"【本课重点】左手练习 C / F / G7 三个最核心的流行与古典三和弦切换，右手注意同音重复时手指轻快弹跳不粘键。";
        s.bookIndex = 1; s.defaultBpm = 112; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            {E4,1,3},{E4,1,3},{E4,2,3},
            {E4,1,3},{E4,1,3},{E4,2,3},
            {E4,1,3},{G4,1,5},{C4,1.5,1},{D4,0.5,2},
            {E4,4,3},
            {F4,1,4},{F4,1,4},{F4,1.5,4},{F4,0.5,4},
            {F4,1,4},{E4,1,3},{E4,1,3},{E4,0.5,3},{E4,0.5,3},
            {E4,1,3},{D4,1,2},{D4,1,2},{E4,1,3},
            {D4,2,2},{G4,2,5},
            {E4,1,3},{E4,1,3},{E4,2,3},
            {E4,1,3},{E4,1,3},{E4,2,3},
            {E4,1,3},{G4,1,5},{C4,1.5,1},{D4,0.5,2},
            {E4,4,3},
            {F4,1,4},{F4,1,4},{F4,1.5,4},{F4,0.5,4},
            {F4,1,4},{E4,1,3},{E4,1,3},{E4,0.5,3},{E4,0.5,3},
            {G4,1,5},{G4,1,5},{F4,1,4},{D4,1,2},
            {C4,4,1}
        });
        for (int bar = 0; bar < 16; ++bar) {
            double b = bar * 4.0;
            if (bar == 4 || bar == 12) {
                addChord(s, 1, b, 2.0, {F3, A3, C4});
                addChord(s, 1, b + 2.0, 2.0, {F3, A3, C4});
            } else if (bar == 6 || bar == 7 || bar == 14) {
                addChord(s, 1, b, 2.0, {G3, B3, D4});
                addChord(s, 1, b + 2.0, 2.0, {G3, B3, D4});
            } else if (bar == 15) {
                addChord(s, 1, b, 4.0, {C3, E3, G3});
            } else {
                addChord(s, 1, b, 2.0, {C3, E3, G3});
                addChord(s, 1, b + 2.0, 2.0, {C3, E3, G3});
            }
        }
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b2_l4_alberti_bass";
        s.title = L"2-4 阿尔贝蒂低音（双手分脑神技）";
        s.bookTitle = L"第二册 · 双手协调进阶";
        s.lessonTip = L"【本课重点】莫扎特最爱用的左手「低-高-中-高」分解和弦！这是克服双手「互相打架」的必经黄金练习，左手越轻柔均匀越好。";
        s.bookIndex = 1; s.defaultBpm = 84; s.beatsPerBar = 4; s.beatUnit = 4;
        // 8 bars of Alberti bass: C - C - F - C - G7 - C - G7 - C
        auto alberti = [&](double b, int n1, int n2, int n3) {
            appendVoice(s, 1, b, {
                {n1,0.5,5,72},{n3,0.5,1,64},{n2,0.5,3,64},{n3,0.5,1,64},
                {n1,0.5,5,70},{n3,0.5,1,62},{n2,0.5,3,62},{n3,0.5,1,62}
            });
        };
        alberti(0.0,  C3, E3, G3);
        alberti(4.0,  C3, E3, G3);
        alberti(8.0,  C3, F3, A3);
        alberti(12.0, C3, E3, G3);
        alberti(16.0, B2, F3, G3);
        alberti(20.0, C3, E3, G3);
        alberti(24.0, B2, D3, G3);
        addChord(s, 1, 28.0, 4.0, {C3, E3, G3}, 76);

        appendVoice(s, 0, 0.0, {
            {E4,2,3},{G4,2,5},
            {C5,1,5},{B4,1,4},{A4,1,3},{G4,1,2},
            {A4,2,4},{F4,2,2},
            {G4,2,3},{E4,2,1},
            {D4,1,2},{E4,1,3},{F4,1,4},{D4,1,2},
            {E4,2,3},{G4,2,5},
            {F4,1,4},{E4,1,3},{D4,1,2},{B3,1,1},
            {C4,4,1}
        });
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b2_l5_c_major_scale";
        s.title = L"2-5 C 大调完整音阶（穿指与跨指）";
        s.bookTitle = L"第二册 · 双手协调进阶";
        s.lessonTip = L"【本课重点】打破五指限制的关键技法！右手上行 1-2-3 后大拇指从下方「穿指」弹 F4；左手下行 1-2-3 后同样大拇指穿指。看清音条上的指法数字！";
        s.bookIndex = 1; s.defaultBpm = 84; s.beatsPerBar = 4; s.beatUnit = 4;
        // Bars 1-4: Right hand up & down
        appendVoice(s, 0, 0.0, {
            {C4,1,1},{D4,1,2},{E4,1,3},{F4,1,1},
            {G4,1,2},{A4,1,3},{B4,1,4},{C5,1,5},
            {B4,1,4},{A4,1,3},{G4,1,2},{F4,1,1},
            {E4,1,3},{D4,1,2},{C4,2,1}
        });
        // Bars 5-8: Left hand up & down
        appendVoice(s, 1, 16.0, {
            {C3,1,5},{D3,1,4},{E3,1,3},{F3,1,2},
            {G3,1,1},{A3,1,3},{B3,1,2},{C4,1,1},
            {B3,1,2},{A3,1,3},{G3,1,1},{F3,1,2},
            {E3,1,3},{D3,1,4},{C3,2,5}
        });
        // Bars 9-12: Both hands together parallel 1 octave
        appendVoice(s, 0, 32.0, {
            {C4,1,1},{D4,1,2},{E4,1,3},{F4,1,1},
            {G4,1,2},{A4,1,3},{B4,1,4},{C5,1,5},
            {B4,1,4},{A4,1,3},{G4,1,2},{F4,1,1},
            {E4,1,3},{D4,1,2},{C4,2,1}
        });
        appendVoice(s, 1, 32.0, {
            {C3,1,5},{D3,1,4},{E3,1,3},{F3,1,2},
            {G3,1,1},{A3,1,3},{B3,1,2},{C4,1,1},
            {B3,1,2},{A3,1,3},{G3,1,1},{F3,1,2},
            {E3,1,3},{D3,1,4},{C3,2,5}
        });
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    // ------------------------------------------------------------------------
    // BOOK 3 · 流畅名曲与古典经典（对标小汤 3 / 拜厄后段）
    // ------------------------------------------------------------------------
    {
        SongData s{};
        s.id = "b3_l1_beyer_etude";
        s.title = L"3-1 拜厄风格双手独立性练习曲";
        s.bookTitle = L"第三册 · 流畅名曲与经典";
        s.lessonTip = L"【本课重点】对标《拜厄 Op.101》中后段：右手练流畅八分音符跑动，左手同步做稳健四分音符反向/平行线条，极大提升双手独立控制力。";
        s.bookIndex = 2; s.defaultBpm = 92; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            {C4,0.5,1},{D4,0.5,2},{E4,0.5,3},{F4,0.5,4}, {G4,0.5,5},{F4,0.5,4},{E4,0.5,3},{D4,0.5,2},
            {E4,0.5,3},{F4,0.5,4},{G4,0.5,5},{E4,0.5,3}, {D4,1,2},{G4,1,5},
            {C4,0.5,1},{E4,0.5,3},{G4,0.5,5},{E4,0.5,3}, {F4,0.5,4},{D4,0.5,2},{B3,0.5,1},{D4,0.5,2},
            {C4,0.5,1},{E4,0.5,3},{G4,0.5,5},{E4,0.5,3}, {C4,2,1},
            {G4,0.5,5},{F4,0.5,4},{E4,0.5,3},{D4,0.5,2}, {E4,0.5,3},{F4,0.5,4},{G4,0.5,5},{E4,0.5,3},
            {F4,0.5,4},{E4,0.5,3},{D4,0.5,2},{C4,0.5,1}, {D4,1,2},{B3,1,1},
            {C4,0.5,1},{D4,0.5,2},{E4,0.5,3},{F4,0.5,4}, {G4,0.5,5},{E4,0.5,3},{D4,0.5,2},{B3,0.5,1},
            {C4,4,1}
        });
        appendVoice(s, 1, 0.0, {
            {C3,1,5},{E3,1,3},{G3,1,1},{E3,1,3},
            {C3,1,5},{E3,1,3},{G3,1,1},{B3,1,1},
            {C3,1,5},{G3,1,1},{F3,1,2},{G3,1,1},
            {C3,1,5},{G3,1,1},{C3,2,5},
            {E3,1,3},{G3,1,1},{C3,1,5},{G3,1,1},
            {D3,1,4},{F3,1,2},{G3,1,1},{G2,1,5},
            {C3,1,5},{F3,1,2},{G3,1,1},{G2,1,5},
            {C3,4,5}
        });
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b3_l2_minuet_in_g";
        s.title = L"3-2 巴赫《G 大调小步舞曲》（BWV Anh. 114）";
        s.bookTitle = L"第三册 · 流畅名曲与经典";
        s.lessonTip = L"【本课重点】最经典的巴洛克复调启蒙！注意 G 大调固定 1 个升号（所有 F 弹黑键 F♯），左右手各自都是优美的独立旋律。";
        s.bookIndex = 2; s.defaultBpm = 104; s.beatsPerBar = 3; s.beatUnit = 4; s.keyFifths = 1;
        // Authentic 16-bar A section of Minuet in G (Petzold / Bach Notebook)
        appendVoice(s, 0, 0.0, {
            {D5,1,5},{G4,0.5,1},{A4,0.5,2},{B4,0.5,3},{C5,0.5,4},
            {D5,1,5},{G4,1,1},{G4,1,1},
            {E5,1,5},{C5,0.5,3},{D5,0.5,4},{E5,0.5,5},{Fs4+12,0.5,4},
            {G5,1,5},{G4,1,1},{G4,1,1},
            {C5,1,4},{D5,0.5,5},{C5,0.5,4},{B4,0.5,3},{A4,0.5,2},
            {B4,1,3},{C5,0.5,4},{B4,0.5,3},{A4,0.5,2},{G4,0.5,1},
            {Fs4,1,2},{G4,0.5,3},{A4,0.5,4},{B4,0.5,5},{G4,0.5,2},
            {A4,3,3},
            {D5,1,5},{G4,0.5,1},{A4,0.5,2},{B4,0.5,3},{C5,0.5,4},
            {D5,1,5},{G4,1,1},{G4,1,1},
            {E5,1,5},{C5,0.5,3},{D5,0.5,4},{E5,0.5,5},{Fs4+12,0.5,4},
            {G5,1,5},{G4,1,1},{G4,1,1},
            {C5,1,4},{D5,0.5,5},{C5,0.5,4},{B4,0.5,3},{A4,0.5,2},
            {B4,1,3},{C5,0.5,4},{B4,0.5,3},{A4,0.5,2},{G4,0.5,1},
            {A4,1,2},{B4,0.5,3},{A4,0.5,2},{G4,0.5,1},{Fs4,0.5,2},
            {G4,3,3}
        });
        appendVoice(s, 1, 0.0, {
            {G3,2,2},{A3,1,1},
            {B3,3,1},
            {C4,3,1},
            {B3,3,2},
            {A3,3,3},
            {G3,3,4},
            {D3,1,5},{B3,1,1},{G3,1,2},
            {D3,1,5},{D3,0.5,5},{C4,0.5,1},{B3,0.5,2},{A3,0.5,3},
            {B3,2,2},{A3,1,3},
            {G3,1,4},{B3,1,2},{G3,1,4},
            {C4,3,1},
            {B3,1,2},{C4,0.5,1},{B3,0.5,2},{A3,0.5,3},{G3,0.5,4},
            {A3,3,3},
            {G3,3,4},
            {D3,2,5},{D3,1,5},
            {G2,3,5}
        });
        s.repeats.push_back({ 0, 15, -1, -1 }); // Authentic baroque A-section repeat :||
        s.dynamics = { {0.0, L"mf"}, {12.0, L"p"}, {24.0, L"mf"}, {36.0, L"f"} };
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b3_l3_canon_in_c";
        s.title = L"3-3 帕赫贝尔《卡农》（新手双手经典版）";
        s.bookTitle = L"第三册 · 流畅名曲与经典";
        s.lessonTip = L"【本课重点】黄金万能和弦走向 C → G → Am → Em → F → C → F → G！左手用流畅的三音分解琵音托起右手卡农主题，踩下延音踏板效果惊艳。";
        s.bookIndex = 2; s.defaultBpm = 76; s.beatsPerBar = 4; s.beatUnit = 4;
        // 8 bars (16 chords, 2 beats each): C G | Am Em | F C | F G  (x2)
        auto arp2 = [&](double b, int r, int f, int o) {
            appendVoice(s, 1, b, { {r,0.5,5,74},{f,0.5,2,68},{o,1.0,1,68} });
        };
        auto canonBass = [&](double off) {
            arp2(off + 0.0,  C3, G3, C4); arp2(off + 2.0,  G2, D3, G3);
            arp2(off + 4.0,  A2, E3, A3); arp2(off + 6.0,  E3, B3, E4);
            arp2(off + 8.0,  F3, C4, F4); arp2(off + 10.0, C3, G3, C4);
            arp2(off + 12.0, F3, C4, F4); arp2(off + 14.0, G2, D3, G3);
        };
        canonBass(0.0);
        canonBass(16.0);
        addChord(s, 1, 32.0, 4.0, {C3, G3, C4}, 76);

        // Phrase 1: lyrical half-note theme; Phrase 2: flowing 8th-note variation
        appendVoice(s, 0, 0.0, {
            {E5,2,5},{D5,2,4}, {C5,2,3},{B4,2,2},
            {A4,2,1},{G4,2,1}, {A4,2,2},{B4,2,3},
            {E5,0.5,5},{C5,0.5,3},{D5,0.5,4},{E5,0.5,5}, {D5,0.5,4},{B4,0.5,2},{G4,0.5,1},{B4,0.5,2},
            {C5,0.5,3},{A4,0.5,1},{B4,0.5,2},{C5,0.5,3}, {B4,0.5,2},{G4,0.5,1},{E4,0.5,1},{G4,0.5,2},
            {A4,0.5,3},{F4,0.5,1},{G4,0.5,2},{A4,0.5,3}, {G4,0.5,2},{E4,0.5,1},{C4,0.5,1},{E4,0.5,2},
            {F4,0.5,3},{A4,0.5,4},{G4,0.5,3},{F4,0.5,2}, {G4,0.5,3},{B4,0.5,4},{D5,0.5,5},{B4,0.5,3},
            {C5,4,4}
        });
        s.dynamics = { {0.0, L"p"}, {16.0, L"mf"}, {32.0, L"p"} };
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b3_l4_fur_elise";
        s.title = L"3-4 贝多芬《致爱丽丝》（经典 A 段）";
        s.bookTitle = L"第三册 · 流畅名曲与经典";
        s.lessonTip = L"【本课重点】每位钢琴学习者的第一首浪漫派名曲！注意右手黑键 D♯5 与左手黑键 G♯3，感受 3/8 拍轻盈流动的接力呼吸感。";
        s.bookIndex = 2; s.defaultBpm = 68; s.beatsPerBar = 3; s.beatUnit = 8;
        // 3/8 bar = 1.5 quarter-note beats; each 16th note = 0.25 quarter beats
        constexpr double s16 = 0.25;
        appendVoice(s, 0, 1.0, {
            // Pickup + Bar 1-4
            {E5,s16,5},{Ds5,s16,4},
            {E5,s16,5},{Ds5,s16,4},{E5,s16,5},{B4,s16,2},{D5,s16,4},{C5,s16,3},
            {A4,0.5,1},{0,s16,0},{C4,s16,1},{E4,s16,2},{A4,s16,4},
            {B4,0.5,5},{0,s16,0},{E4,s16,1},{Gs4,s16,3},{B4,s16,4},
            {C5,0.5,5},{0,s16,0},{E4,s16,1},{E5,s16,5},{Ds5,s16,4},
            // Bar 5-8
            {E5,s16,5},{Ds5,s16,4},{E5,s16,5},{B4,s16,2},{D5,s16,4},{C5,s16,3},
            {A4,0.5,1},{0,s16,0},{C4,s16,1},{E4,s16,2},{A4,s16,4},
            {B4,0.5,5},{0,s16,0},{E4,s16,1},{C5,s16,4},{B4,s16,3},
            {A4,1.0,2}
        });
        // Authentic Left hand arpeggios aligned with bars 2,3,4 and 6,7,8
        appendVoice(s, 1, 3.0, {
            {A2,s16,5,74},{E3,s16,2,68},{A3,s16,1,68}, {0,0.75,0},
            {E2,s16,5,74},{E3,s16,2,68},{Gs3,s16,1,68}, {0,0.75,0},
            {A2,s16,5,74},{E3,s16,2,68},{A3,s16,1,68}, {0,2.25,0},
            {A2,s16,5,74},{E3,s16,2,68},{A3,s16,1,68}, {0,0.75,0},
            {E2,s16,5,74},{E3,s16,2,68},{Gs3,s16,1,68}, {0,0.75,0},
            {A2,s16,5,74},{E3,s16,2,68},{A3,0.5,1,68}
        });
        s.dynamics = { {1.0, L"pp"}, {7.5, L"p"} };
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }

    {
        SongData s{};
        s.id = "b3_l5_lullaby";
        s.title = L"3-5 舒伯特《摇篮曲》（连奏与弱奏表达）";
        s.bookTitle = L"第三册 · 流畅名曲与经典";
        s.lessonTip = L"【本课重点】练习右手歌唱般的连奏（Legato）与左右手音量层次：右手温暖清晰（mf），左手像摇篮一样轻柔摇晃（p）。";
        s.bookIndex = 2; s.defaultBpm = 72; s.beatsPerBar = 4; s.beatUnit = 4;
        appendVoice(s, 0, 0.0, {
            {E4,1.5,3,80},{E4,0.5,3,74},{G4,1,5,82},{E4,1,3,76},
            {D4,1.5,2,78},{C4,0.5,1,72},{D4,2,2,76},
            {E4,1,3,78},{F4,1,4,82},{G4,1,5,84},{E4,1,3,76},
            {D4,3,2,74},{0,1,0},
            {E4,1.5,3,82},{G4,0.5,5,80},{A4,1,5,86},{G4,1,4,80},
            {F4,1.5,3,80},{E4,0.5,2,74},{D4,2,1,76},
            {E4,1,3,78},{C4,1,1,74},{D4,1,2,76},{B3,1,1,72},
            {C4,4,1,76}
        });
        auto rockBar = [&](double b, int root, int fifth, int third) {
            appendVoice(s, 1, b, {
                {root,1,5,62},{fifth,1,1,56},{third,1,3,56},{fifth,1,1,54}
            });
        };
        rockBar(0.0,  C3, G3, E3);
        rockBar(4.0,  G2, G3, D3);
        rockBar(8.0,  C3, G3, E3);
        rockBar(12.0, G2, G3, D3);
        rockBar(16.0, C3, G3, E3);
        rockBar(20.0, F3, C4, A3);
        rockBar(24.0, G2, G3, D3);
        addChord(s, 1, 28.0, 4.0, {C3, E3, G3}, 62);
        s.dynamics = { {0.0, L"p"}, {16.0, L"mf"}, {24.0, L"p"} };
        finalizeSong(s);
        songs_.push_back(std::move(s));
    }
}

} // namespace piano
