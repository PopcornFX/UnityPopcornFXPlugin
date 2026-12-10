//----------------------------------------------------------------------------
// Copyright Persistant Studios, SARL.
// https://popcornfx.com/popcornfx-community-license/
//----------------------------------------------------------------------------
using UnityEngine;

namespace PopcornFX
{
	public class PKFxLoopFX : MonoBehaviour
	{
		public PKFxEmitter m_Fx = null;
		public float m_LoopTime = 1.0f;
		private float m_CurTime = 0.0f;

		// Start is called before the first frame update
		void Start()
		{
			if (m_Fx == null)
				m_Fx = GetComponent<PKFxEmitter>();
			if (m_Fx == null)
				Debug.LogError("[PopcornFX] Could not retrieve the PKFxEmitter to loop...", this);
		}

		// Update is called once per frame
		void Update()
		{
			if (m_Fx == null || m_LoopTime <= 0.0f)
				return;
			float frameDt = (PKFxManager.UseFixedDT ? Time.fixedDeltaTime : Time.smoothDeltaTime) * PKFxManager.TimeMultiplier;
			m_CurTime += frameDt;
			if (m_CurTime < m_LoopTime)
				return;
			m_CurTime %= m_LoopTime;
			if (m_Fx.Alive)
			{
				// Stopped by the user: let it die, the loop resumes once it is no longer alive
				if (m_Fx.Stopped)
					return;
				m_Fx.TerminateEffect();
			}
			m_Fx.StartEffectWithDt(m_CurTime);
		}
	}
}
