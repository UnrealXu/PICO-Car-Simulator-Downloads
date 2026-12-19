// XY are centimetres across and up the inclined windshield. All paths are fixed to the glass.
if (!Front) return float4(1, 0, 0, 0);
if (Motion.x < 0 && Weather.z < 0.0001) return float4(saturate(Weather.x*30), 0, 0, 0);
float stroke = saturate(Motion.x);
float sweep = 0.5 - 0.5 * cos(stroke * 6.2831853);
float rainKeep = 1, snowLimit = 1, blade = 0, bevel = 0, lip = 0;
[unroll] for (int i = 0; i < 2; ++i)
{
    float2 d = Pane - float2(i == 0 ? Width * 0.84 : Width * 0.14, -1.8);
    float nearR = Width * (i == 0 ? 0.29 : 0.36);
    float farR = Width * (i == 0 ? 1.15 : 1.13);
    float rest = i == 0 ? 0.077 : 0.139;
    float travel = i == 0 ? 1.79 : 1.46;
    float angle = rest + travel * sweep;
    float2 axis = float2(-cos(angle), sin(angle));
    float2 perp = float2(axis.y, -axis.x);
    float along = dot(axis,d), crossD = dot(perp,d);
    float t = saturate((along-nearR)/(farR-nearR));
    float curve = 0.64 * sin(3.14159*t);
    float bladeDistance = crossD - curve;
    float aa = clamp(fwidth(bladeDistance),0.07,0.42);
    float rubber = (1-smoothstep(0.49-aa,0.60+aa,abs(bladeDistance))) *
        smoothstep(nearR-0.4,nearR+0.3,along) * (1-smoothstep(farR-0.5,farR+0.2,along));
    float hub = lerp(nearR,farR,0.49);
    float armLine = crossD - lerp(-1.4,0.56,saturate(along/hub));
    float arm = (1-smoothstep(0.60-aa,0.84+aa,abs(armLine))) *
        smoothstep(0.0,1.0,along) * (1-smoothstep(hub-0.2,hub+0.6,along));
    if (Motion.x >= 0)
    {
        blade = max(blade,max(rubber,arm));
        bevel = max(bevel,max(arm*smoothstep(0.15,0.7,armLine),rubber*smoothstep(0.1,0.55,bladeDistance)));
    }
    float r = length(d);
    float theta = atan2(d.y,-d.x) - curve/max(r,1);
    float sector = smoothstep(nearR-0.7,nearR+0.6,r)*(1-smoothstep(farR-0.4,farR+0.8,r)) *
        smoothstep(rest-0.015,rest+0.008,theta)*(1-smoothstep(rest+travel-0.008,rest+travel+0.014,theta));
    float outward = acos(clamp(1-2*(theta-rest)/travel,-1,1)) / 6.2831853;
    float back = 1-outward;
    float phase = max(Motion.x,1.0*(Motion.x<0));
    float age = Motion.y * (phase>=back ? phase-back : phase>=outward ? phase-outward : Motion.z+phase-back);
    if (Motion.w > 0 && Motion.x < 0) continue; // Fresh precipitation before the first sweep.
    rainKeep = min(rainKeep,lerp(1,smoothstep(0.10,1.85,age),sector));
    snowLimit = min(snowLimit,lerp(1,saturate(Weather.y*age*0.092),sector));
    float endLip = exp2(-abs(theta-rest-travel)*r*1.7) * step(nearR,r)*step(r,farR);
    lip = max(lip,endLip*saturate(Weather.z*1.7));
}
float snow = 0;
if (Weather.z > 0.0001)
{
    struct FGrain {
        float hash(float2 p) {
            float3 h = frac(p.xyx * float3(.1031,.1030,.0973));
            h += dot(h,h.yzx+33.33);
            return frac((h.x+h.y)*h.z);
        }
        float noise(float2 p) {
            float2 c=floor(p), f=frac(p); f=f*f*(3-2*f);
            return lerp(lerp(hash(c),hash(c+float2(1,0)),f.x),
                        lerp(hash(c+float2(0,1)),hash(c+1),f.x),f.y);
        }
    } g;
    float2 warped = Pane + 2.4*float2(g.noise(Pane*.17),g.noise(Pane*.21+8.7));
    float grain = .44*g.noise(warped*.23)+.36*g.noise(warped*1.41)+.20*g.noise(Pane*4.1);
    float mass = min(Weather.z,snowLimit);
    float edge = max(smoothstep(Width*.72,Width,abs(Pane.x)),1-smoothstep(2,20,Pane.y));
    snow = smoothstep(.72-mass*.64,.87-mass*.64,grain+edge*mass*.10) * saturate(mass*12);
    snow = saturate(snow*(.65+.31*grain)+lip*(.28+.35*grain));
}
return float4(rainKeep*saturate(Weather.x*30),snow,blade,bevel);
