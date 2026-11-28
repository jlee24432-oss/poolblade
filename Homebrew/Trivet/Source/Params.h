// One flat table describes every parameter. The engine, the one-click planner, state, MIDI map and UI all use the flat index.
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

constexpr int kBands = 16;

enum BF { bOn, bShape, bFreq, bGain, bQ, bSlope, bPlace, bFocus, bMode, bRange, bThr, bAutoThr, bRatio, bAtk, bRel, bExt, bTrack, kBF };
enum Shape { sBell, sLowShelf, sHighShelf, sLowCut, sHighCut, sNotch, sBandPass, sTilt, sAllPass };

enum G { gEqOn, gScale, gShift, gChar, gDrive, gOrder, gLat, gOS, gMatch, gIn, gOut, gMix, gBypass, gAmount,
    cOn, cStyle, cThr, cAuto, cRatio, cKnee, cRange, cAtk, cRel, cHold, cLook, cMix, cMake, cAutoMk, cLink, cChan,
    cUpThr, cUpAmt, cProtect, cSync, cChar, cDrive, cExt, cFilt, cHP, cLP, cBF, cBG, cListen,
    mOn, mX1, mX2, mT0, mT1, mT2, mR0, mR1, mR2, mAtk, mRel,
    rOn, rSize, rDecay, rDecSync, rPre, rPreSync, rMix, rWidth, rDist, rER, rModD, rModR,
    rLoF, rLoX, rMdF, rMdX, rHiF, rHiX, rDuck, rDuckA, rDuckR, rGate, rGateT, rGateH, rGateR, rFreeze,
    rPEQ, rLC, rHC, rP1F, rP1G, rP1P, rP2F, rP2G, rP2P, kG };

constexpr int kGlobal0 = kBands * kBF;
constexpr int kNumParams = kGlobal0 + kG;
inline constexpr int bp (int band, int field) { return band * kBF + field; }
inline constexpr int gp (int g) { return kGlobal0 + g; }

// MIDI-learn targets that are not parameters
enum Action { tOneClick = kNumParams, tUndo, tSwapAB, tBandFreq, tBandGain, tBandQ, tBandSelect, kNumTargets };

struct PDef { const char* id; const char* name; char type; float lo, hi, def, centre; const char* unit; const char* choices; };

inline const PDef* bandDefs()
{
    static const PDef d[kBF] = {
        { "on","On",'B',0,1,0,0,"","" },
        { "shape","Shape",'C',0,0,0,0,"","Bell|Low shelf|High shelf|Low cut|High cut|Notch|Band pass|Tilt|All pass" },
        { "freq","Freq",'F',10,20000,1000,640,"Hz","" },
        { "gain","Gain",'F',-30,30,0,0,"dB","" },
        { "q","Q",'F',0.05f,40,1,1,"","" },
        { "slope","Slope",'C',0,0,1,0,"","6|12|18|24|36|48|72|96" },
        { "place","Place",'C',0,0,0,0,"","Stereo|Left|Right|Mid|Side" },
        { "focus","Focus",'C',0,0,0,0,"","All|Transient|Sustain" },
        { "mode","Mode",'C',0,0,0,0,"","Static|Dynamic|Spectral" },
        { "range","Range",'F',-24,24,-6,0,"dB","" },
        { "thr","Thresh",'F',-80,0,-30,0,"dB","" },
        { "auto","Auto thr",'B',0,1,1,0,"","" },
        { "ratio","Ratio",'F',1.1f,20,3,4,":1","" },
        { "atk","Attack",'F',0.1f,200,8,10,"ms","" },
        { "rel","Release",'F',5,2000,120,150,"ms","" },
        { "ext","Ext key",'B',0,1,0,0,"","" },
        { "track","Track pitch",'B',0,1,0,0,"","" } };
    return d;
}

inline const PDef* globalDefs()
{
    static const char* notes = "Off|1/32|1/16|1/8T|1/8|1/8D|1/4|1/4D|1/2|1 bar";
    static const PDef d[kG] = {
        { "eqOn","EQ On",'B',0,1,1,0,"","" },
        { "gScale","EQ Scale",'F',-100,200,100,0,"%","" },
        { "gShift","EQ Shift",'F',-24,24,0,0,"st","" },
        { "gChar","EQ Character",'C',0,0,0,0,"","Clean|Warm|Tube|Crunch" },
        { "gDrive","EQ Drive",'F',-6,24,0,0,"dB","" },
        { "gOrder","Order",'C',0,0,0,0,"","EQ > Comp|Comp > EQ" },
        { "gLat","Latency",'C',0,0,0,0,"","Zero|Low|Mix" },
        { "gOS","Oversample",'C',0,0,0,0,"","1x|2x|4x" },
        { "gMatch","Level match",'C',0,0,0,0,"","Off|Live|Hold" },
        { "gIn","Input",'F',-24,24,0,0,"dB","" },
        { "gOut","Output",'F',-24,24,0,0,"dB","" },
        { "gMix","Global mix",'F',0,100,100,0,"%","" },
        { "gBypass","Bypass",'B',0,1,0,0,"","" },
        { "gAmount","Auto amount",'F',0,150,100,0,"%","" },

        { "cOn","Comp On",'B',0,1,0,0,"","" },
        { "cStyle","Style",'C',0,0,0,0,"","Clean|Glue|Punch|Opto|Vocal|Pump|Smooth|Stack 3-band" },
        { "cThr","Threshold",'F',-60,0,-20,0,"dB","" },
        { "cAuto","Auto thr",'B',0,1,0,0,"","" },
        { "cRatio","Ratio",'F',1,30,3,4,":1","" },
        { "cKnee","Knee",'F',0,36,9,0,"dB","" },
        { "cRange","Range",'F',0,48,48,12,"dB","" },
        { "cAtk","Attack",'F',0.02f,250,10,10,"ms","" },
        { "cRel","Release",'F',5,2500,120,150,"ms","" },
        { "cHold","Hold",'F',0,500,0,60,"ms","" },
        { "cLook","Lookahead",'F',0,10,0,0,"ms","" },
        { "cMix","Comp mix",'F',0,100,100,0,"%","" },
        { "cMake","Makeup",'F',-12,24,0,0,"dB","" },
        { "cAutoMk","Auto makeup",'B',0,1,0,0,"","" },
        { "cLink","Stereo link",'F',0,100,100,0,"%","" },
        { "cChan","Channels",'C',0,0,0,0,"","Stereo|Mid|Side|M+S" },
        { "cUpThr","Up thresh",'F',-70,0,-40,0,"dB","" },
        { "cUpAmt","Up amount",'F',0,18,0,0,"dB","" },
        { "cProtect","Protect hits",'F',0,100,0,0,"%","" },
        { "cSync","Release sync",'C',0,0,0,0,"",notes },
        { "cChar","Comp Character",'C',0,0,0,0,"","Clean|Warm|Tube|Crunch" },
        { "cDrive","Comp Drive",'F',-6,24,0,0,"dB","" },
        { "cExt","External key",'B',0,1,0,0,"","" },
        { "cFilt","Key filter",'B',0,1,0,0,"","" },
        { "cHP","Key low cut",'F',10,2000,90,150,"Hz","" },
        { "cLP","Key high cut",'F',500,20000,20000,5000,"Hz","" },
        { "cBF","Key bell",'F',20,20000,3000,640,"Hz","" },
        { "cBG","Key bell gain",'F',-18,18,0,0,"dB","" },
        { "cListen","Key listen",'B',0,1,0,0,"","" },

        { "mOn","Expander On",'B',0,1,0,0,"","" },
        { "mX1","Low/mid split",'F',40,1000,150,200,"Hz","" },
        { "mX2","Mid/high split",'F',1000,14000,3000,4000,"Hz","" },
        { "mT0","Low thr",'F',-80,0,-45,0,"dB","" },
        { "mT1","Mid thr",'F',-80,0,-45,0,"dB","" },
        { "mT2","High thr",'F',-80,0,-50,0,"dB","" },
        { "mR0","Low range",'F',-40,12,0,0,"dB","" },
        { "mR1","Mid range",'F',-40,12,0,0,"dB","" },
        { "mR2","High range",'F',-40,12,0,0,"dB","" },
        { "mAtk","Exp attack",'F',0.1f,100,2,8,"ms","" },
        { "mRel","Exp release",'F',10,1000,120,120,"ms","" },

        { "rOn","Reverb On",'B',0,1,0,0,"","" },
        { "rSize","Size",'F',0,100,40,0,"%","" },
        { "rDecay","Decay",'F',0.15f,20,1.6f,2,"s","" },
        { "rDecSync","Decay sync",'C',0,0,0,0,"","Off|1 beat|2 beats|1 bar|2 bars|4 bars" },
        { "rPre","Predelay",'F',0,300,15,60,"ms","" },
        { "rPreSync","Predelay sync",'C',0,0,0,0,"",notes },
        { "rMix","Reverb mix",'F',0,100,20,0,"%","" },
        { "rWidth","Width",'F',0,150,100,0,"%","" },
        { "rDist","Distance",'F',0,100,40,0,"%","" },
        { "rER","Early level",'F',-30,6,0,0,"dB","" },
        { "rModD","Mod depth",'F',0,100,20,0,"%","" },
        { "rModR","Mod rate",'F',0.05f,4,0.6f,0.6f,"Hz","" },
        { "rLoF","Low freq",'F',40,1000,200,200,"Hz","" },
        { "rLoX","Low decay",'F',20,300,100,100,"%","" },
        { "rMdF","Mid freq",'F',100,8000,1000,1000,"Hz","" },
        { "rMdX","Mid decay",'F',20,300,100,100,"%","" },
        { "rHiF","High freq",'F',1000,16000,5000,5000,"Hz","" },
        { "rHiX","High decay",'F',10,200,60,60,"%","" },
        { "rDuck","Duck",'F',0,24,0,0,"dB","" },
        { "rDuckA","Duck attack",'F',0.5f,200,10,15,"ms","" },
        { "rDuckR","Duck release",'F',20,2000,250,250,"ms","" },
        { "rGate","Gate",'B',0,1,0,0,"","" },
        { "rGateT","Gate thr",'F',-70,0,-35,0,"dB","" },
        { "rGateH","Gate hold",'F',10,1500,200,250,"ms","" },
        { "rGateR","Gate fade",'F',5,1500,80,120,"ms","" },
        { "rFreeze","Freeze",'B',0,1,0,0,"","" },
        { "rPEQ","Post EQ",'B',0,1,1,0,"","" },
        { "rLC","Low cut",'F',10,1000,20,120,"Hz","" },
        { "rHC","High cut",'F',1000,20000,20000,6000,"Hz","" },
        { "rP1F","Bell 1",'F',30,16000,350,640,"Hz","" },
        { "rP1G","Gain 1",'F',-18,18,0,0,"dB","" },
        { "rP1P","Place 1",'C',0,0,0,0,"","Stereo|Mid|Side" },
        { "rP2F","Bell 2",'F',30,16000,3000,640,"Hz","" },
        { "rP2G","Gain 2",'F',-18,18,0,0,"dB","" },
        { "rP2P","Place 2",'C',0,0,0,0,"","Stereo|Mid|Side" } };
    return d;
}

inline const PDef& pdef (int i) { return i < kGlobal0 ? bandDefs()[i % kBF] : globalDefs()[i - kGlobal0]; }
inline juce::String pid (int i) { return i < kGlobal0 ? "b" + juce::String (i / kBF + 1) + "_" + pdef (i).id : juce::String (pdef (i).id); }
inline juce::String pname (int i) { return i < kGlobal0 ? "Band " + juce::String (i / kBF + 1) + " " + pdef (i).name : juce::String (pdef (i).name); }
inline juce::StringArray pchoices (int i) { return juce::StringArray::fromTokens (pdef (i).choices, "|", ""); }
inline float defaultValue (int i)
{
    if (i < kGlobal0 && i % kBF == bFreq) return (float) (40.0 * std::pow (400.0, (i / kBF) / (double) (kBands - 1)));
    return pdef (i).def;
}
