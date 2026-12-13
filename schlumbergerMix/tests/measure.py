"""Measure the shipped C++ entry point against independent AC nodal equations."""
import csv
import subprocess
import sys
import numpy as np

def render(x, sr, trim=0, fader=0, hp=0, lp=0, noise=0, tone=()):
    args = [sys.argv[1], 'render', sr, trim, fader, hp, lp, noise, *tone]
    data = subprocess.run(list(map(str, args)), input=np.asarray(x, dtype='f4').tobytes(),
                          stdout=subprocess.PIPE, check=True).stdout
    y = np.frombuffer(data, dtype='f4').astype(float)
    assert len(x) == len(y) and np.isfinite(y).all()
    return y

def db(x):
    return 20*np.log10(max(abs(x), 1e-16))

out = csv.writer(sys.stdout)
out.writerow(['measurement','rate_hz','setting','frequency_hz','value','unit'])
for sr in (44100,48000,88200,96000,176400,192000):
    n = sr*2
    impulse = np.zeros(n)
    impulse[0] = .01
    for fader in (-20,0,6):
        y = render(impulse,sr,fader=fader)
        resp = np.fft.rfft(y)/impulse[0]
        for hz in (2,20,40,100,1000,6000,12000,20000):
            double_rate = sr < 88200
            fs = sr * (2 if double_rate else 1)
            h = resp[2*hz] * np.exp(2j*np.pi*hz*(63 if double_rate else 0)/sr)
            assert abs(db(h)-fader)<1 if hz==1000 else abs(h)<4
            out.writerow(['amplitude',sr,fader,hz,db(h),'dB'])
            out.writerow(['phase',sr,fader,hz,np.angle(h,deg=True),'deg'])
        out.writerow(['impulse_peak',sr,fader,'',max(abs(y)),'FS'])
    for hp,lp,hz in ((1,0,40),(2,0,80),(3,0,120),(0,1,6000),(0,2,12000)):
        y=render(impulse,sr,hp=hp,lp=lp)
        curve=np.fft.rfft(y)/np.fft.rfft(render(impulse,sr))
        for f in (20,hz,1000,20000):
            out.writerow(['cut_curve',sr,f'{hp}/{lp}',f,db(curve[2*f]),'dB'])
        assert abs(db(curve[2*hz])+3.0103)<1.5
    probe=impulse[:sr//2]
    neutral=np.fft.rfft(render(probe,sr))
    for band,frequencies in enumerate(((50,100),(700,1200,2000,2800,4000,5600),(6000,12000))):
        for index,hz in enumerate(frequencies):
            for gain in (-12,-9,-6,-3,3,6,9,12):
                settings=[0,0,0,0,2,0,0]
                settings[band]=gain
                settings[3+band]=index
                response=np.fft.rfft(render(probe,sr,tone=settings))/neutral
                for freq in (20,hz,1000,20000):
                    value=response[freq//2]
                    out.writerow(['EQ_gain',sr,f'{band}/{hz}/{gain}',freq,db(value),'dB'])
                    out.writerow(['EQ_phase',sr,f'{band}/{hz}/{gain}',freq,np.angle(value,deg=True),'deg'])
                if band==1:
                    # Peak moves with bilinear frequency warping.
                    fs=sr*(2 if sr<88200 else 1)
                    center=round(fs/np.pi*np.arctan(np.pi*hz/fs)/2)
                    assert abs(db(response[center])-gain)<0.6
                else:
                    # Drawing specifies the labelled extreme at f0.
                    assert abs(db(response[hz//2])-gain)<2.6
    
    t=np.arange(n)/sr
    for hz in (80,997,6001):
        for level in (-36,-18,0,12,24):
            y=render(np.sin(2*np.pi*hz*t),sr,trim=level)[sr:]
            spec=abs(np.fft.rfft(y))*2/sr
            harms=spec[2*hz:min(sr//2,10*hz)+1:hz]
            thd=np.linalg.norm(harms)/spec[hz]
            out.writerow(['THD_inband',sr,level,hz,db(thd),'dBc'])
            out.writerow(['fundamental_gain',sr,level,hz,db(spec[hz])-level,'dB'])
            if level<=0: assert thd<.001
            if level==24: assert max(abs(y))<6 and thd>.01
    pair=.5*(np.sin(2*np.pi*19000*t)+np.sin(2*np.pi*20000*t))
    for level in (-18,24):
        spec=abs(np.fft.rfft(render(pair,sr,trim=level)[sr:]))
        for f in (1000,18000):
            out.writerow(['IMD_CCIF',sr,level,f,db(spec[f]/spec[19000]),'dBc'])
    hz=int(sr*.21)+1
    spec=abs(np.fft.rfft(render(np.sin(2*np.pi*hz*t),sr,trim=24)[sr:]))
    alias=sr-3*hz
    out.writerow(['folded_third',sr,24,alias,db(spec[alias]/spec[hz]),'dBc'])
    for noise in (0,1):
        y=render(np.zeros(n),sr,noise=noise)[sr:]
        spectrum=np.fft.rfft(y)/sr
        rms=np.sqrt(2*np.sum(abs(spectrum[20:20001])**2))
        out.writerow(['noise_20Hz_20kHz',sr,noise,'',db(rms),'dBFS_RMS'])
        assert (rms>0)==bool(noise)
    step=np.zeros(3*sr)
    step[sr//2:sr]=1
    y=render(step,sr)
    assert max(abs(y))<2 and abs(y[-1])<.002
    out.writerow(['step_peak',sr,0,'',max(abs(y)),'FS'])
    out.writerow(['step_tail_2s',sr,0,'',y[-1],'FS'])
