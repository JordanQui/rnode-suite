* Mellotron 400 electronics, from the owner's manual:
*   p.13 pre-amplifier WME 290 type LNP, p.14 volume and tone control,
*   p.12 line amplifier WME 289 type LAB, p.10 35 heads of 3 mH in series.
* Transistor models are generic small-signal parts close to the types on the
* drawings (WP109 = BC109 C, ZTX500, ZTX331/BC107, ZTX531).
.model WP109 NPN(IS=1.8E-14 BF=520 NF=0.9955 VAF=69.7 IKF=0.14 ISE=5E-14 NE=1.46 BR=35.5 RB=10 RE=0.5 RC=0.3 CJE=1.3E-11 CJC=4E-12 TF=6.4E-10 TR=5E-8)
.model Z331  NPN(IS=1.8E-14 BF=300 NF=0.9955 VAF=80 IKF=0.14 ISE=5E-14 NE=1.46 BR=35 RB=10 RE=0.5 RC=0.3 CJE=1.3E-11 CJC=4E-12 TF=6.4E-10 TR=5E-8)
.model Z500  PNP(IS=3E-14 BF=180 VAF=50 IKF=0.2 ISE=5E-14 NE=1.5 BR=10 RB=10 RE=0.4 RC=0.4 CJE=2E-11 CJC=8E-12 TF=7E-10 TR=5E-8)
.model D4148 D(IS=2.52E-9 RS=0.568 N=1.752 CJO=4E-12 TT=2E-8)

* pre-amplifier: in out vcc(30 V)
.subckt preamp in out vcc
R1 vcc v1 2.2k
C1 v1 0 160u
C2 in b1 20u
Q1 c1 b1 e1 WP109
Re1 e1 0 100
Rc1 v1 c1 470k
Q2 c2 c1 e2 WP109
D1 e2 0 D4148
Rc2 v1 c2 220k
Cm c1 c2 50p
Q3 e3 c2 o Z500
R4 v1 o 4.7k
R5 e3 0 270
C5 e3 0 200u
Rb e3 b1 220k
Rf1 e1 f 82k
Rf2 f o 2.2meg
Cf f o 5n
C6 o out 10u
Rleak out 0 10meg
.ends

* volume (10k log, position {vol} 0..1 of the resistance) and tone
* (25k log rheostat, {tone} ohm)
.subckt voltone in out vol=1 tone=25k
C1 in a 470n
Rv1 a w {10k*(1-vol)+1}
Rv2 w 0 {10k*vol+1}
R1 w t 120k
R2 t out 560
Rleak out 0 10meg
C2 t x 470n
Rt x 0 {tone+1}
.ends

* line amplifier: in out vcc; the lower output device is a PNP (ZTX531):
* drawn with its emitter arrow on the wrong side in the manual
.subckt lineamp in out vcc
R1 vcc v1 220
C1 v1 0 100u
C2 in b1 32u
Rb1 b1 0 180k
Rf b1 mid 470k
Q1 c1 b1 e1 Z331
Re e1 0 12k
Ce e1 0 32u
R2 v1 bs 22k
R3 bs d1 22k
Cb bs mid 10u
D1 d1 d2 D4148
D2 d2 d3 D4148
D3 d3 c1 D4148
Q2 vcc d1 u Z331
Ru u mid 100
Rl mid l 100
Q3 0 c1 l Z500
Co mid out 80u
Rlo out 0 100k
.ends
