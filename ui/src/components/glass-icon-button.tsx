import type { ReactNode } from 'react'
import { GlassButton, type GlassButtonProps } from '@/components/liquid-glass/glass-button'
import { cn } from '@/lib/utils'

type Props = Omit<GlassButtonProps, 'children' | 'icon' | 'size' | 'material' | 'aria-label' | 'aria-pressed'> & {
  label: string
  icon: ReactNode
  size?: 'sm' | 'md'
  tone?: 'neutral' | 'danger'
  active?: boolean
}

export function GlassIconButton({ label, icon, size = 'md', tone = 'neutral',
  active, className, title, ...props }: Props) {
  return <GlassButton
    {...props}
    material="tinted"
    size={size}
    aria-label={label}
    aria-pressed={active}
    title={title ?? label}
    className={cn('!px-0', size === 'sm' ? 'w-8' : 'w-10',
      tone === 'danger' ? 'bg-rose-50 text-rose-600' : 'bg-slate-100 text-slate-500',
      active && 'bg-blue-100 text-blue-600', className)}
  >{icon}</GlassButton>
}
