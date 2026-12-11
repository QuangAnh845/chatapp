import { expect, type Page } from '@playwright/test'

export async function login(page: Page, username: string) {
  await page.goto('/')
  await page.getByLabel('Tên đăng nhập', { exact: true }).fill(username)
  await page.getByLabel('Mật khẩu', { exact: true }).fill('Chatapp123!')
  await page.getByRole('button', { name: 'Đăng nhập', exact: true }).click()
  await expect(page.getByRole('button', { name: 'Tài khoản của tôi', exact: true })).toBeVisible()
}
export async function findUser(page: Page, username: string) {
  await page.getByRole('button', { name: 'Tìm bạn mới', exact: true }).click()
  const dialog = page.getByRole('dialog', { name: 'Tìm bạn mới', exact: true })
  await dialog.getByLabel('Tìm bạn bằng username').fill(`@${username}`)
  await dialog.getByRole('button', { name: 'Tìm kiếm', exact: true }).click()
  return dialog
}
export async function befriend(sender: Page, receiver: Page, username: string) {
  const dialog = await findUser(sender, username)
  await dialog.getByRole('button', { name: 'Kết bạn', exact: true }).click()
  await expect(dialog.getByRole('region', { name: 'Kết quả tìm bạn' })).toContainText('Đã gửi yêu cầu')
  await dialog.getByRole('button', { name: 'Đóng tìm bạn', exact: true }).click()
  await receiver.getByRole('region', { name: 'Yêu cầu kết bạn mới' }).getByRole('button', { name: 'Chấp nhận kết bạn', exact: true }).click()
  await expect(receiver.getByRole('region', { name: 'Yêu cầu kết bạn mới' })).toHaveCount(0)
}

export async function logout(page: Page) {
  const button = page.getByRole('button', { name: 'Đăng xuất', exact: true })
  if (!await button.isVisible()) {
    const account = page.getByRole('button', { name: 'Tài khoản của tôi', exact: true })
    if (!await account.isVisible()) await page.getByRole('button', { name: 'Quay lại danh sách', exact: true }).click()
    await account.click()
  }
  await button.click()
  await expect(page.getByRole('button', { name: 'Đăng nhập', exact: true })).toBeVisible()
}
