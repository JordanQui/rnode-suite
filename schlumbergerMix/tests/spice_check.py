"""Cross-check the native DSP against continuous-time ngspice AC analysis."""
from pathlib import Path
import re
import tempfile
import subprocess
import sys
import numpy as np

def spice(deck, folder):
    (folder/'card.cir').write_text(deck)
    subprocess.run([sys.argv[2],'-b','card.cir'],cwd=folder,check=True,stdout=subprocess.DEVNULL)
    f,re,im=np.loadtxt(folder/'response.dat',skiprows=1).T
    return f,re+1j*im

def pot_position():
    lo,hi=0.,1.
    for _ in range(60):
        p=(lo+hi)/2
        lower=1/(1/(5000*p)+1/150000)
        if lower/(50+5000*(1-p)+lower)*(1+3920/1780)<1: lo=p
        else: hi=p
    return (lo+hi)/2

base=Path(__file__).with_name('reference.cir').read_text().replace('pos=0.317',f'pos={pot_position()}')
# Change the actual switch connections in an independent SPICE deck.
boost=(base.replace('R32 0 pr 1Meg','Rtap m1 pr 0.001')
       .replace('R73 hl b5','R73 hl b1').replace('R72 b5 hr','R72 b1 hr')
       .replace('C13 b1 b5','C13 b1 b1').replace('C12bass b9 b5','C12bass b9 b1')
       .replace('R57 hl h1','R57 hl neg3').replace('R56 h1 h2','R56 neg3 h2')
       .replace('R52 h4 neg3','R52 h4 h5').replace('R51 neg3 h6','R51 h5 h6'))
with tempfile.TemporaryDirectory() as d:
    for label,deck,gain in [('neutral',base,0),('three boosts',boost,12)]:
        freq,ref=spice(deck,Path(d))
        # Optional independent vendor model. Do not redistribute its source.
        if len(sys.argv)>3:
            vendor=deck.replace('Vin primary', '.include "'+str(Path(sys.argv[3]).resolve())+'"\n'
                +'Vcc cc 0 15\nVee ee 0 -15\nVlocalP cp 0 14.3\nVlocalN cn 0 -14.3\nVin primary')
            def replace_amp(match):
                index,plus,minus,out=match.groups()
                rails='cp cn' if index=='1' else 'cc ee'
                return f'Xamp{index} {plus} {minus} {rails} {out} LF356/NS'
            vendor=re.sub(r'G([12346]) 0 pole\d (\w+) (\w+) 1\nRp[^\n]*\nCp[^\n]*\nEbuf\d (o\d) 0 pole\d 0 1',
                          replace_amp,vendor)
            vendor=vendor.replace('Epot out 0 plus neg 1e9','Xpot plus neg cc ee out LF356/NS')
            vf,vh=spice(vendor,Path(d))
            for hz in (20,1000,20000):
                ratio=np.interp(hz,vf,vh)/np.interp(hz,freq,ref)
                print(label,hz,'Hz vendor minus reference',round(20*np.log10(abs(ratio)),5),'dB',
                      round(np.angle(ratio,deg=True),4),'deg')
        for sr in (44100,48000,88200,96000,176400,192000):
            impulse=np.zeros(sr*2,'f4')
            impulse[0]=.001
            cmd=[sys.argv[1],'render',sr,0,0,0,0,0,gain,gain,gain,0,2,0,0]
            y=np.frombuffer(subprocess.run(list(map(str,cmd)),input=impulse.tobytes(),
                                           stdout=subprocess.PIPE,check=True).stdout,'f4')
            hz=np.unique(np.geomspace(20,20000,130).astype(int))
            fs=sr*(2 if sr<88200 else 1)
            discrete=np.fft.rfft(y.astype(float))[2*hz]/impulse[0]
            if fs!=sr: discrete*=np.exp(2j*np.pi*63*hz/sr)
            warped=fs/np.pi*np.tan(np.pi*hz/fs)
            expected=np.interp(warped,freq,ref)
            # The output amplifier uses a backward-Euler compensation state.
            k=(1+3920/1780)*fs/(2*np.pi*5e6)
            expected/=1+k*(1-np.exp(-2j*np.pi*hz/fs))
            error=discrete/expected
            db=np.max(np.abs(20*np.log10(abs(error))))
            phase=np.max(abs(np.angle(error,deg=True)))
            analog=np.interp(hz,freq,ref)/(1+1j*(1+3920/1780)*hz/5e6)
            physical=discrete/analog
            print(label,sr,'numerical',round(db,5),'dB',round(phase,5),'deg',
                  'same-frequency max',round(max(abs(20*np.log10(abs(physical)))),4),'dB',
                  round(max(abs(np.angle(physical,deg=True))),4),'deg')
            assert db<.035 and phase<.18
